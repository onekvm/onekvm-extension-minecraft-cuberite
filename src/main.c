#define _GNU_SOURCE

#include "log.h"

#include <json-c/json.h>

#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static const char kExtensionID[] = "minecraft-cuberite";
static const int kDefaultPort = 25565;
static const int kDefaultMaxPlayers = 2;
static const int kDefaultViewDistance = 4;

struct Settings {
  bool service_enabled;
  int listen_port;
  int max_players;
  int view_distance;
  bool authenticate;
};

static json_object *Field(json_object *object, const char *name) {
  json_object *value = NULL;
  if (object == NULL || !json_object_object_get_ex(object, name, &value))
    return NULL;
  return value;
}

static const char *StringField(json_object *object, const char *name,
                               const char *fallback) {
  json_object *value = Field(object, name);
  if (value == NULL || !json_object_is_type(value, json_type_string))
    return fallback;
  return json_object_get_string(value);
}

static bool BoolField(json_object *object, const char *name, bool fallback) {
  json_object *value = Field(object, name);
  if (value == NULL || !json_object_is_type(value, json_type_boolean))
    return fallback;
  return json_object_get_boolean(value);
}

static int IntField(json_object *object, const char *name, int fallback) {
  json_object *value = Field(object, name);
  if (value == NULL || !json_object_is_type(value, json_type_int))
    return fallback;
  return json_object_get_int(value);
}

static struct Settings SettingsFrom(json_object *object) {
  struct Settings settings = {
      .service_enabled = true,
      .listen_port = kDefaultPort,
      .max_players = kDefaultMaxPlayers,
      .view_distance = kDefaultViewDistance,
      .authenticate = false,
  };
  if (object == NULL)
    return settings;
  settings.service_enabled = BoolField(object, "service_enabled", true);
  settings.listen_port = IntField(object, "listen_port", kDefaultPort);
  settings.max_players = IntField(object, "max_players", kDefaultMaxPlayers);
  settings.view_distance =
      IntField(object, "view_distance", kDefaultViewDistance);
  settings.authenticate = BoolField(object, "authenticate", false);
  return settings;
}

static bool ValidSettings(const struct Settings *settings) {
  if (settings->listen_port < 1024 || settings->listen_port > 65535)
    return false;
  if (settings->max_players < 1 || settings->max_players > 4)
    return false;
  if (settings->view_distance < 2 || settings->view_distance > 8)
    return false;
  return true;
}

static json_object *RemoveAction(void) {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("remove"));
  json_object_object_add(action, "name", json_object_new_string("server"));
  return action;
}

static json_object *RemoveAllAction(void) {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("remove_all"));
  return action;
}

static json_object *EnsureAction(void) {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("ensure"));
  json_object_object_add(action, "name", json_object_new_string("server"));
  json_object *command = json_object_new_array();
  json_object_array_add(command,
                       json_object_new_string("bin/onekvm-minecraft-cuberite"));
  json_object_array_add(command, json_object_new_string("--run"));
  json_object_object_add(action, "command", command);
  json_object_object_add(action, "restart",
                         json_object_new_string("on-failure"));
  return action;
}

static void PrintPlan(json_object *actions, json_object *response) {
  json_object *plan = json_object_new_object();
  json_object_object_add(plan, "actions", actions);
  if (response != NULL)
    json_object_object_add(plan, "response", response);
  puts(json_object_to_json_string_ext(plan, JSON_C_TO_STRING_PLAIN));
  json_object_put(plan);
}

static bool PortOpen(int port) {
  int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0)
    return false;
  struct sockaddr_in address = {
      .sin_family = AF_INET,
      .sin_port = htons((uint16_t)port),
      .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
  };
  int connected = connect(fd, (struct sockaddr *)&address, sizeof(address));
  if (connected == 0) {
    close(fd);
    return true;
  }
  if (errno != EINPROGRESS) {
    close(fd);
    return false;
  }
  struct pollfd wait = {.fd = fd, .events = POLLOUT};
  int ready = poll(&wait, 1, 200);
  int error = 0;
  socklen_t length = sizeof(error);
  bool ok = ready > 0 &&
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 &&
            error == 0;
  close(fd);
  return ok;
}

static bool DataReadOnly(const char *path) {
  struct statvfs fs;
  return path != NULL && statvfs(path, &fs) == 0 && (fs.f_flag & ST_RDONLY);
}

static char *ReadAll(FILE *input) {
  size_t cap = 4096;
  size_t len = 0;
  char *buffer = malloc(cap);
  if (buffer == NULL)
    return NULL;
  while (1) {
    if (len + 1024 > cap) {
      if (cap > (1U << 20)) {
        free(buffer);
        return NULL;
      }
      cap *= 2;
      char *grown = realloc(buffer, cap);
      if (grown == NULL) {
        free(buffer);
        return NULL;
      }
      buffer = grown;
    }
    size_t n = fread(buffer + len, 1, cap - len - 1, input);
    len += n;
    if (n == 0)
      break;
  }
  buffer[len] = '\0';
  return buffer;
}

static int Controller(void) {
  char *input = ReadAll(stdin);
  if (input == NULL) {
    fprintf(stderr, "controller event exceeds 1 MiB or is unreadable\n");
    return 1;
  }
  json_object *event = json_tokener_parse(input);
  free(input);
  if (event == NULL || !json_object_is_type(event, json_type_object)) {
    fprintf(stderr, "invalid controller event\n");
    if (event != NULL)
      json_object_put(event);
    return 1;
  }

  const char *event_name = StringField(event, "event", "");
  const char *extension_id = StringField(event, "extension_id", "");
  if (extension_id[0] != '\0' && strcmp(extension_id, kExtensionID) != 0) {
    fprintf(stderr, "unexpected extension id %s\n", extension_id);
    json_object_put(event);
    return 1;
  }

  bool enabled = BoolField(event, "enabled", false);
  struct Settings settings = SettingsFrom(Field(event, "settings"));
  if (!ValidSettings(&settings)) {
    fprintf(stderr, "runtime settings are out of range\n");
    json_object_put(event);
    return 1;
  }
  json_object *actions = json_object_new_array();

  if (strcmp(event_name, "invoke") == 0) {
    const char *method = StringField(event, "method", "");
    if (strcmp(method, "status") != 0) {
      fprintf(stderr, "unsupported method %s\n", method);
      json_object_put(actions);
      json_object_put(event);
      return 1;
    }
    json_object *response = json_object_new_object();
    json_object_object_add(response, "listening",
                           json_object_new_boolean(enabled && settings.service_enabled &&
                                                   PortOpen(settings.listen_port)));
    json_object_object_add(response, "data_read_only",
                           json_object_new_boolean(DataReadOnly(getenv("ONEKVM_EXTENSION_DATA"))));
    json_object_object_add(response, "listen_port",
                           json_object_new_int(settings.listen_port));
    json_object_object_add(response, "max_players",
                           json_object_new_int(settings.max_players));
    json_object_object_add(response, "view_distance",
                           json_object_new_int(settings.view_distance));
    json_object_object_add(response, "authenticate",
                           json_object_new_boolean(settings.authenticate));
    PrintPlan(actions, response);
    json_object_put(event);
    return 0;
  }

  if (strcmp(event_name, "enable") != 0 && strcmp(event_name, "disable") != 0 &&
      strcmp(event_name, "config_changed") != 0 &&
      strcmp(event_name, "reconcile") != 0) {
    fprintf(stderr, "unsupported controller event %s\n", event_name);
    json_object_put(actions);
    json_object_put(event);
    return 1;
  }

  if (!enabled || !settings.service_enabled ||
      strcmp(event_name, "disable") == 0) {
    json_object_array_add(actions, RemoveAllAction());
  } else {
    if (strcmp(event_name, "config_changed") == 0)
      json_object_array_add(actions, RemoveAction());
    json_object_array_add(actions, EnsureAction());
  }
  PrintPlan(actions, NULL);
  json_object_put(event);
  return 0;
}

static bool Exists(const char *path) {
  struct stat st;
  return stat(path, &st) == 0;
}

static bool MkdirParents(const char *path) {
  char tmp[PATH_MAX];
  size_t len = strnlen(path, sizeof(tmp));
  if (len == 0 || len >= sizeof(tmp))
    return false;
  memcpy(tmp, path, len + 1);
  for (char *cursor = tmp + 1; *cursor != '\0'; ++cursor) {
    if (*cursor != '/')
      continue;
    *cursor = '\0';
    if (mkdir(tmp, 0750) < 0 && errno != EEXIST)
      return false;
    *cursor = '/';
  }
  return true;
}

static bool WriteFile(const char *path, const char *body) {
  if (!MkdirParents(path))
    return false;
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0640);
  if (fd < 0)
    return false;
  size_t len = strlen(body);
  ssize_t written = write(fd, body, len);
  int ok = close(fd) == 0;
  return ok && written == (ssize_t)len;
}

static bool CopyFile(const char *from, const char *to) {
  if (!MkdirParents(to))
    return false;
  int in = open(from, O_RDONLY | O_CLOEXEC);
  if (in < 0)
    return false;
  int out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0640);
  if (out < 0) {
    close(in);
    return errno == EEXIST;
  }
  char buf[8192];
  while (1) {
    ssize_t n = read(in, buf, sizeof(buf));
    if (n < 0) {
      close(in);
      close(out);
      return false;
    }
    if (n == 0)
      break;
    if (write(out, buf, (size_t)n) != n) {
      close(in);
      close(out);
      return false;
    }
  }
  close(in);
  return close(out) == 0;
}

static bool CopyTree(const char *from, const char *to);

static bool CopyDir(const char *from, const char *to) {
  if (!MkdirParents(to))
    return false;
  if (mkdir(to, 0750) < 0 && errno != EEXIST)
    return false;
  DIR *dir = opendir(from);
  if (dir == NULL)
    return false;
  bool ok = true;
  struct dirent *entry;
  while (ok && (entry = readdir(dir)) != NULL) {
    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
      continue;
    char src[PATH_MAX];
    char dst[PATH_MAX];
    if (snprintf(src, sizeof(src), "%s/%s", from, entry->d_name) >=
            (int)sizeof(src) ||
        snprintf(dst, sizeof(dst), "%s/%s", to, entry->d_name) >=
            (int)sizeof(dst)) {
      ok = false;
      break;
    }
    ok = CopyTree(src, dst);
  }
  closedir(dir);
  return ok;
}

static bool CopyTree(const char *from, const char *to) {
  struct stat st;
  if (stat(from, &st) < 0) {
    fprintf(stderr, "missing packaged file %s\n", from);
    return false;
  }
  if (S_ISDIR(st.st_mode)) {
    if (!CopyDir(from, to)) {
      fprintf(stderr, "copy dir %s -> %s: %s\n", from, to, strerror(errno));
      return false;
    }
    return true;
  }
  if (Exists(to))
    return true;
  if (!CopyFile(from, to)) {
    fprintf(stderr, "copy file %s -> %s: %s\n", from, to, strerror(errno));
    return false;
  }
  return true;
}

static bool Join(char *out, size_t cap, const char *a, const char *b) {
  return snprintf(out, cap, "%s/%s", a, b) < (int)cap;
}

static bool SeedServer(const char *root, const char *data,
                       const struct Settings *settings) {
  char packaged[PATH_MAX];
  char dest[PATH_MAX];
  char from[PATH_MAX];
  if (!Join(packaged, sizeof(packaged), root, "server"))
    return false;
  const char *files[] = {"brewing.txt", "crafting.txt", "furnace.txt",
                         "items.ini",   "monsters.ini", "favicon.png",
                         NULL};
  for (int i = 0; files[i] != NULL; ++i) {
    if (!Join(from, sizeof(from), packaged, files[i]) ||
        !Join(dest, sizeof(dest), data, files[i]) || !CopyTree(from, dest))
      return false;
  }
  const char *dirs[] = {"Prefabs", "Protocol", "Plugins/Core",
                        "Plugins/InfoDump.lua", "Plugins/InfoReg.lua", NULL};
  for (int i = 0; dirs[i] != NULL; ++i) {
    if (!Join(from, sizeof(from), packaged, dirs[i]) ||
        !Join(dest, sizeof(dest), data, dirs[i]) || !CopyTree(from, dest))
      return false;
  }

  char settings_ini[1024];
  snprintf(settings_ini, sizeof(settings_ini),
           "[Authentication]\nAuthenticate=%d\n\n[Server]\n"
           "Description=OneKVM Cuberite\nMaxPlayers=%d\nPorts=%d\n"
           "DefaultViewDistance=%d\n\n[Worlds]\nDefaultWorld=world\n\n"
           "[WorldPaths]\nworld=world\n\n[Plugins]\nCore=1\nChatLog=0\n"
           "ProtectionAreas=0\n\n[DeadlockDetect]\nEnabled=1\n"
           "IntervalSec=30\n\n[MojangAPI]\nNameToUUIDServer=\n"
           "UUIDToProfileServer=\n",
           settings->authenticate ? 1 : 0, settings->max_players,
           settings->listen_port, settings->view_distance);
  if (!Join(dest, sizeof(dest), data, "settings.ini") ||
      !WriteFile(dest, settings_ini)) {
    fprintf(stderr, "cannot write settings.ini\n");
    return false;
  }
  if (!Join(dest, sizeof(dest), data, "webadmin.ini") ||
      !WriteFile(dest, "[WebAdmin]\nEnabled=0\nPorts=8080\n")) {
    fprintf(stderr, "cannot write webadmin.ini\n");
    return false;
  }
  if (!Join(dest, sizeof(dest), data, "world/world.ini"))
    return false;
  if (!Exists(dest)) {
    if (!WriteFile(dest,
                   "[General]\nDimension=Overworld\nUnusedChunkCap=16\n\n"
                   "[SpawnPosition]\nX=0\nY=80\nZ=0\nMaxViewDistance=8\n"
                   "PregenerateDistance=0\n\n[Monsters]\nAnimalsOn=0\n"
                   "Types=\n\n[Physics]\nWaterSimulator=Vanilla\n"
                   "LavaSimulator=Vanilla\nSand=1\n")) {
      fprintf(stderr, "cannot write world.ini\n");
      return false;
    }
  }
  return true;
}

static bool ExtensionRoot(char *out, size_t cap) {
  char self[PATH_MAX];
  ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
  if (n <= 0)
    return false;
  self[n] = '\0';
  char *slash = strrchr(self, '/');
  if (slash == NULL)
    return false;
  *slash = '\0';
  slash = strrchr(self, '/');
  if (slash == NULL)
    return false;
  *slash = '\0';
  if (strlen(self) >= cap)
    return false;
  memcpy(out, self, strlen(self) + 1);
  return true;
}

static int Run(void) {
  const char *data_dir = getenv("ONEKVM_EXTENSION_DATA");
  const char *config_dir = getenv("ONEKVM_EXTENSION_CONFIG");
  if (data_dir == NULL || data_dir[0] == '\0') {
    fprintf(stderr, "ONEKVM_EXTENSION_DATA is not set\n");
    return 1;
  }
  if (config_dir == NULL || config_dir[0] == '\0') {
    fprintf(stderr, "ONEKVM_EXTENSION_CONFIG is not set\n");
    return 1;
  }

  char root[PATH_MAX];
  char binary[PATH_MAX];
  if (!ExtensionRoot(root, sizeof(root))) {
    fprintf(stderr, "cannot resolve extension root\n");
    return 1;
  }
  if (!Join(binary, sizeof(binary), root, "server/Cuberite") ||
      !Exists(binary)) {
    fprintf(stderr, "Cuberite binary is not packaged\n");
    return 1;
  }

  struct Settings settings = SettingsFrom(NULL);
  char config_path[PATH_MAX];
  if (!Join(config_path, sizeof(config_path), config_dir, "config.json"))
    return 1;
  FILE *input = fopen(config_path, "r");
  if (input != NULL) {
    char *text = ReadAll(input);
    fclose(input);
    if (text == NULL) {
      fprintf(stderr, "cannot read runtime settings\n");
      return 1;
    }
    json_object *parsed = json_tokener_parse(text);
    free(text);
    if (parsed == NULL || !json_object_is_type(parsed, json_type_object)) {
      fprintf(stderr, "invalid runtime settings\n");
      if (parsed != NULL)
        json_object_put(parsed);
      return 1;
    }
    settings = SettingsFrom(parsed);
    json_object_put(parsed);
  }
  if (!ValidSettings(&settings)) {
    fprintf(stderr, "runtime settings are out of range\n");
    return 1;
  }

  if (mkdir(data_dir, 0750) < 0 && errno != EEXIST) {
    fprintf(stderr, "create data directory: %s\n", strerror(errno));
    return 1;
  }
  if (DataReadOnly(data_dir)) {
    fprintf(stderr, "Minecraft needs writable userdata to save worlds: %s\n",
            data_dir);
    return 1;
  }
  if (!SeedServer(root, data_dir, &settings))
    return 1;
  if (chdir(data_dir) != 0) {
    fprintf(stderr, "chdir %s: %s\n", data_dir, strerror(errno));
    return 1;
  }
  return RunLogServer(binary);
}

int main(int argc, char **argv) {
  if (argc == 2 && strcmp(argv[1], "--health") == 0)
    return 0;
  if (argc == 2 && strcmp(argv[1], "--controller") == 0)
    return Controller();
  if (argc == 2 && strcmp(argv[1], "--run") == 0)
    return Run();
  fprintf(stderr,
          "usage: onekvm-minecraft-cuberite [--health|--controller|--run]\n");
  return 2;
}
