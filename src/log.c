#define _GNU_SOURCE

#include "log.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#define kMaxClients 4
#define kMaxHttp 8192
#define kMaxWs 4096
#define kHistory 200
#define kLineMax 512
#define kWsMagic "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

static volatile sig_atomic_t g_stopping;

static void OnStop(int signo) {
  (void)signo;
  g_stopping = 1;
}

static bool WriteAll(int fd, const void *data, size_t length) {
  const uint8_t *bytes = data;
  size_t written = 0;
  while (written < length) {
    ssize_t n = send(fd, bytes + written, length - written, MSG_NOSIGNAL);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      return false;
    written += (size_t)n;
  }
  return true;
}

static bool ReadExact(int fd, void *data, size_t length) {
  uint8_t *bytes = data;
  size_t got = 0;
  while (got < length) {
    ssize_t n = read(fd, bytes + got, length - got);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      return false;
    got += (size_t)n;
  }
  return true;
}

static uint32_t Rotl(uint32_t value, int bits) {
  return (value << bits) | (value >> (32 - bits));
}

static void Sha1(const uint8_t *data, size_t length, uint8_t out[20]) {
  uint32_t h0 = 0x67452301, h1 = 0xEFCDAB89, h2 = 0x98BADCFE, h3 = 0x10325476,
           h4 = 0xC3D2E1F0;
  uint64_t bit_length = (uint64_t)length * 8;
  size_t padded = length + 1;
  while ((padded % 64) != 56)
    padded++;
  padded += 8;
  uint8_t *message = calloc(1, padded);
  if (message == NULL)
    return;
  memcpy(message, data, length);
  message[length] = 0x80;
  for (int i = 0; i < 8; ++i)
    message[padded - 8 + i] = (uint8_t)(bit_length >> ((7 - i) * 8));
  for (size_t offset = 0; offset < padded; offset += 64) {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i)
      w[i] = ((uint32_t)message[offset + i * 4] << 24) |
             ((uint32_t)message[offset + i * 4 + 1] << 16) |
             ((uint32_t)message[offset + i * 4 + 2] << 8) |
             (uint32_t)message[offset + i * 4 + 3];
    for (int i = 16; i < 80; ++i)
      w[i] = Rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | ((~b) & d);
        k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6;
      }
      uint32_t temp = Rotl(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = Rotl(b, 30);
      b = a;
      a = temp;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
  }
  free(message);
  uint32_t digest[5] = {h0, h1, h2, h3, h4};
  for (int i = 0; i < 5; ++i) {
    out[i * 4] = (uint8_t)(digest[i] >> 24);
    out[i * 4 + 1] = (uint8_t)(digest[i] >> 16);
    out[i * 4 + 2] = (uint8_t)(digest[i] >> 8);
    out[i * 4 + 3] = (uint8_t)digest[i];
  }
}

static void Base64(const uint8_t *data, size_t length, char *out, size_t cap) {
  static const char kTable[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t n = 0;
  for (size_t i = 0; i < length && n + 4 < cap; i += 3) {
    uint32_t v = ((uint32_t)data[i] << 16) |
                 ((i + 1 < length ? data[i + 1] : 0) << 8) |
                 (i + 2 < length ? data[i + 2] : 0);
    out[n++] = kTable[(v >> 18) & 63];
    out[n++] = kTable[(v >> 12) & 63];
    out[n++] = i + 1 < length ? kTable[(v >> 6) & 63] : '=';
    out[n++] = i + 2 < length ? kTable[v & 63] : '=';
  }
  if (n < cap)
    out[n] = '\0';
}

static bool HeaderValue(const char *request, const char *name, char *out,
                        size_t cap) {
  size_t name_len = strlen(name);
  const char *line = request;
  while (*line != '\0') {
    const char *end = strstr(line, "\r\n");
    size_t len = end == NULL ? strlen(line) : (size_t)(end - line);
    if (len > name_len + 1) {
      bool match = true;
      for (size_t i = 0; i < name_len; ++i) {
        if (tolower((unsigned char)line[i]) !=
            tolower((unsigned char)name[i])) {
          match = false;
          break;
        }
      }
      if (match && line[name_len] == ':') {
        const char *value = line + name_len + 1;
        while (*value == ' ' || *value == '\t')
          ++value;
        size_t value_len = (line + len) - value;
        if (value_len >= cap)
          value_len = cap - 1;
        memcpy(out, value, value_len);
        out[value_len] = '\0';
        return true;
      }
    }
    if (end == NULL)
      break;
    line = end + 2;
  }
  return false;
}

static bool SendWs(int fd, uint8_t opcode, const void *data, size_t length) {
  uint8_t header[4];
  size_t header_length = 2;
  header[0] = (uint8_t)(0x80u | opcode);
  if (length < 126) {
    header[1] = (uint8_t)length;
  } else if (length <= 0xffff) {
    header[1] = 126;
    header[2] = (uint8_t)(length >> 8);
    header[3] = (uint8_t)length;
    header_length = 4;
  } else {
    return false;
  }
  return WriteAll(fd, header, header_length) &&
         (length == 0 || WriteAll(fd, data, length));
}

static bool ReadWs(int fd, uint8_t *opcode) {
  uint8_t header[2];
  if (!ReadExact(fd, header, 2))
    return false;
  *opcode = header[0] & 0x0f;
  bool masked = (header[1] & 0x80) != 0;
  uint64_t length = header[1] & 0x7f;
  if (length == 126) {
    uint8_t ext[2];
    if (!ReadExact(fd, ext, 2))
      return false;
    length = ((uint64_t)ext[0] << 8) | ext[1];
  } else if (length == 127) {
    return false;
  }
  if (length > kMaxWs)
    return false;
  uint8_t mask[4] = {0};
  if (masked && !ReadExact(fd, mask, 4))
    return false;
  uint8_t payload[kMaxWs];
  if (length > 0 && !ReadExact(fd, payload, (size_t)length))
    return false;
  if (*opcode == 9)
    return SendWs(fd, 10, payload, (size_t)length);
  return *opcode != 8;
}

static bool AcceptWs(int fd, const char *request) {
  char key[128];
  if (!HeaderValue(request, "Sec-WebSocket-Key", key, sizeof(key)) ||
      key[0] == '\0')
    return false;
  char joined[192];
  snprintf(joined, sizeof(joined), "%s%s", key, kWsMagic);
  uint8_t digest[20];
  Sha1((const uint8_t *)joined, strlen(joined), digest);
  char accept[32];
  Base64(digest, sizeof(digest), accept, sizeof(accept));
  char response[256];
  int n = snprintf(response, sizeof(response),
                   "HTTP/1.1 101 Switching Protocols\r\n"
                   "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                   "Sec-WebSocket-Accept: %s\r\n\r\n",
                   accept);
  if (n < 0 || (size_t)n >= sizeof(response))
    return false;
  return WriteAll(fd, response, (size_t)n);
}

static int ListenLogSocket(void) {
  const char *directory = getenv("ONEKVM_EXTENSION_SOCKET");
  if (directory == NULL || directory[0] == '\0') {
    fprintf(stderr, "ONEKVM_EXTENSION_SOCKET is not set\n");
    return -1;
  }
  char path[108];
  if (snprintf(path, sizeof(path), "%s/log.sock", directory) >= (int)sizeof(path))
    return -1;
  unlink(path);
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0)
    return -1;
  struct sockaddr_un address = {.sun_family = AF_UNIX};
  memcpy(address.sun_path, path, strlen(path) + 1);
  if (bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
      listen(fd, 4) < 0) {
    close(fd);
    return -1;
  }
  chmod(path, 0660);
  return fd;
}

static pid_t StartCuberite(const char *binary, int *stdout_fd) {
  int pipefd[2];
  if (pipe(pipefd) < 0)
    return -1;
  pid_t pid = fork();
  if (pid < 0) {
    close(pipefd[0]);
    close(pipefd[1]);
    return -1;
  }
  if (pid == 0) {
    dup2(pipefd[1], STDOUT_FILENO);
    dup2(pipefd[1], STDERR_FILENO);
    if (pipefd[0] != STDOUT_FILENO && pipefd[0] != STDERR_FILENO)
      close(pipefd[0]);
    if (pipefd[1] != STDOUT_FILENO && pipefd[1] != STDERR_FILENO)
      close(pipefd[1]);
    execl(binary, "Cuberite", "--no-output-buffering", "--no-log-file",
          "--detached", (char *)NULL);
    _exit(127);
  }
  close(pipefd[1]);
  fcntl(pipefd[0], F_SETFL, O_NONBLOCK);
  *stdout_fd = pipefd[0];
  return pid;
}

struct History {
  char *lines[kHistory];
  int count;
  int next;
};

static void HistoryAdd(struct History *history, const char *line) {
  size_t len = strlen(line);
  if (len > kLineMax - 1)
    len = kLineMax - 1;
  char *copy = malloc(len + 1);
  if (copy == NULL)
    return;
  memcpy(copy, line, len);
  copy[len] = '\0';
  if (history->count < kHistory) {
    history->lines[history->count++] = copy;
    return;
  }
  free(history->lines[history->next]);
  history->lines[history->next] = copy;
  history->next = (history->next + 1) % kHistory;
}

static void HistorySend(const struct History *history, int fd) {
  int start = history->count < kHistory ? 0 : history->next;
  int total = history->count < kHistory ? history->count : kHistory;
  for (int i = 0; i < total; ++i) {
    const char *line = history->lines[(start + i) % kHistory];
    if (line == NULL)
      continue;
    if (!SendWs(fd, 1, line, strlen(line)))
      break;
  }
}

static void Broadcast(int *clients, const char *line) {
  size_t len = strlen(line);
  for (int i = 0; i < kMaxClients; ++i) {
    if (clients[i] < 0)
      continue;
    if (!SendWs(clients[i], 1, line, len)) {
      close(clients[i]);
      clients[i] = -1;
    }
  }
}

static bool Handshake(int fd) {
  char request[kMaxHttp];
  size_t n = 0;
  while (n + 1 < sizeof(request)) {
    ssize_t got = read(fd, request + n, sizeof(request) - 1 - n);
    if (got < 0 && errno == EINTR)
      continue;
    if (got <= 0)
      return false;
    n += (size_t)got;
    request[n] = '\0';
    if (strstr(request, "\r\n\r\n") != NULL)
      return AcceptWs(fd, request);
  }
  return false;
}

int RunLogServer(const char *cuberite_binary) {
  struct sigaction action = {.sa_handler = OnStop};
  sigemptyset(&action.sa_mask);
  sigaction(SIGTERM, &action, NULL);
  sigaction(SIGINT, &action, NULL);
  signal(SIGPIPE, SIG_IGN);

  int stdout_fd = -1;
  pid_t child = StartCuberite(cuberite_binary, &stdout_fd);
  if (child <= 0) {
    fprintf(stderr, "start Cuberite: %s\n", strerror(errno));
    return 1;
  }
  int listen_fd = ListenLogSocket();
  if (listen_fd < 0) {
    fprintf(stderr, "listen on log.sock: %s\n", strerror(errno));
    kill(child, SIGTERM);
    waitpid(child, NULL, 0);
    return 1;
  }

  int clients[kMaxClients];
  for (int i = 0; i < kMaxClients; ++i)
    clients[i] = -1;
  struct History history = {0};
  char pending[kLineMax];
  size_t pending_len = 0;

  bool stop_sent = false;
  bool drain_ok = true;
  bool pipe_open = true;
  int status = 0;
  while (true) {
    if (g_stopping && !stop_sent) {
      kill(child, SIGTERM);
      stop_sent = true;
    }
    if (!pipe_open) {
      pid_t ended = waitpid(child, &status, WNOHANG);
      if (ended == child)
        break;
      if (ended < 0 && errno != EINTR) {
        drain_ok = false;
        break;
      }
    }
    struct pollfd fds[2 + kMaxClients];
    fds[0] = (struct pollfd){.fd = stop_sent ? -1 : listen_fd, .events = POLLIN};
    fds[1] = (struct pollfd){.fd = pipe_open ? stdout_fd : -1, .events = POLLIN};
    for (int i = 0; i < kMaxClients; ++i)
      fds[2 + i] = (struct pollfd){.fd = clients[i],
                                   .events = clients[i] >= 0 ? POLLIN : 0};
    int ready = poll(fds, 2 + kMaxClients, 1000);
    if (ready < 0) {
      if (errno == EINTR)
        continue;
      drain_ok = false;
      break;
    }
    if (fds[0].revents & POLLIN) {
      int client = accept4(listen_fd, NULL, NULL, SOCK_CLOEXEC);
      if (client >= 0) {
        const struct timeval timeout = {.tv_sec = 1};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
        int slot = -1;
        for (int i = 0; i < kMaxClients; ++i) {
          if (clients[i] < 0) {
            slot = i;
            break;
          }
        }
        if (slot < 0 || !Handshake(client)) {
          close(client);
        } else {
          clients[slot] = client;
          HistorySend(&history, client);
        }
      }
    }
    if (fds[1].revents & (POLLIN | POLLHUP)) {
      char buffer[1024];
      ssize_t n = read(stdout_fd, buffer, sizeof(buffer));
      if (n <= 0) {
        if (n < 0 && (errno == EAGAIN || errno == EINTR))
          continue;
        pipe_open = false;
        if (n < 0)
          drain_ok = false;
        continue;
      }
      for (ssize_t i = 0; i < n; ++i) {
        char ch = buffer[i];
        if (ch == '\r')
          continue;
        if (ch == '\n' || pending_len + 1 >= sizeof(pending)) {
          pending[pending_len] = '\0';
          if (pending_len > 0) {
            HistoryAdd(&history, pending);
            Broadcast(clients, pending);
          }
          pending_len = 0;
          if (ch != '\n') {
            pending[pending_len++] = ch;
          }
          continue;
        }
        pending[pending_len++] = ch;
      }
    }
    for (int i = 0; i < kMaxClients; ++i) {
      if (clients[i] < 0 || (fds[2 + i].revents & (POLLIN | POLLHUP)) == 0)
        continue;
      uint8_t opcode = 0;
      if (!ReadWs(clients[i], &opcode)) {
        close(clients[i]);
        clients[i] = -1;
      }
    }
  }

  if (!drain_ok) {
    kill(child, SIGTERM);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {}
  }
  for (int i = 0; i < kMaxClients; ++i) {
    if (clients[i] >= 0)
      close(clients[i]);
  }
  close(stdout_fd);
  close(listen_fd);
  for (int i = 0; i < history.count && i < kHistory; ++i)
    free(history.lines[i]);
  if (!drain_ok || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    fprintf(stderr, "Cuberite did not finish successfully (status %d)\n", status);
    return 1;
  }
  if (stop_sent) {
    int data_fd = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (data_fd < 0 || syncfs(data_fd) != 0) {
      fprintf(stderr, "sync Minecraft world data: %s\n", strerror(errno));
      if (data_fd >= 0)
        close(data_fd);
      return 1;
    }
    close(data_fd);
    fprintf(stderr, "Minecraft world data saved\n");
  }
  return 0;
}
