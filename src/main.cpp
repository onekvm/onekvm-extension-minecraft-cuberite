#include <json-c/json.h>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::string_view kExtensionID = "cuberite";
constexpr int kDefaultPort = 25565;
constexpr int kDefaultMaxPlayers = 2;
constexpr int kDefaultViewDistance = 4;
constexpr bool kDefaultAuthenticate = false;

struct Settings {
  bool service_enabled = true;
  int listen_port = kDefaultPort;
  int max_players = kDefaultMaxPlayers;
  int view_distance = kDefaultViewDistance;
  bool authenticate = kDefaultAuthenticate;
};

std::string ReadStream(std::istream &input) {
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

json_object *Parse(const std::string &text, std::string &error) {
  json_tokener *tokener = json_tokener_new();
  if (tokener == nullptr) {
    error = "allocate JSON parser";
    return nullptr;
  }
  json_object *value = json_tokener_parse_ex(tokener, text.data(),
                                             static_cast<int>(text.size()));
  const json_tokener_error status = json_tokener_get_error(tokener);
  if (status != json_tokener_success || value == nullptr) {
    error = json_tokener_error_desc(status);
    if (value != nullptr)
      json_object_put(value);
    value = nullptr;
  }
  json_tokener_free(tokener);
  return value;
}

json_object *Field(json_object *object, const char *name) {
  json_object *value = nullptr;
  return object != nullptr && json_object_object_get_ex(object, name, &value)
             ? value
             : nullptr;
}

std::string StringField(json_object *object, const char *name,
                        std::string fallback = {}) {
  json_object *value = Field(object, name);
  return value != nullptr && json_object_is_type(value, json_type_string)
             ? json_object_get_string(value)
             : std::move(fallback);
}

bool BoolField(json_object *object, const char *name, bool fallback) {
  json_object *value = Field(object, name);
  return value != nullptr && json_object_is_type(value, json_type_boolean)
             ? json_object_get_boolean(value)
             : fallback;
}

int IntField(json_object *object, const char *name, int fallback) {
  json_object *value = Field(object, name);
  return value != nullptr && json_object_is_type(value, json_type_int)
             ? json_object_get_int(value)
             : fallback;
}

Settings SettingsFrom(json_object *object) {
  Settings settings;
  if (object == nullptr)
    return settings;
  settings.service_enabled = BoolField(object, "service_enabled", true);
  settings.listen_port = IntField(object, "listen_port", kDefaultPort);
  settings.max_players = IntField(object, "max_players", kDefaultMaxPlayers);
  settings.view_distance =
      IntField(object, "view_distance", kDefaultViewDistance);
  settings.authenticate =
      BoolField(object, "authenticate", kDefaultAuthenticate);
  return settings;
}

bool ValidSettings(const Settings &settings) {
  if (settings.listen_port < 1024 || settings.listen_port > 65535)
    return false;
  if (settings.max_players < 1 || settings.max_players > 4)
    return false;
  if (settings.view_distance < 2 || settings.view_distance > 8)
    return false;
  return true;
}

json_object *RemoveAction() {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("remove"));
  json_object_object_add(action, "name", json_object_new_string("server"));
  return action;
}

json_object *RemoveAllAction() {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("remove_all"));
  return action;
}

json_object *EnsureAction() {
  json_object *action = json_object_new_object();
  json_object_object_add(action, "type", json_object_new_string("ensure"));
  json_object_object_add(action, "name", json_object_new_string("server"));
  json_object *command = json_object_new_array();
  json_object_array_add(command, json_object_new_string("bin/onekvm-cuberite"));
  json_object_array_add(command, json_object_new_string("--run"));
  json_object_object_add(action, "command", command);
  json_object_object_add(action, "restart",
                         json_object_new_string("on-failure"));
  return action;
}

void PrintPlan(json_object *actions, json_object *response = nullptr) {
  json_object *plan = json_object_new_object();
  json_object_object_add(plan, "actions", actions);
  if (response != nullptr)
    json_object_object_add(plan, "response", response);
  std::cout << json_object_to_json_string_ext(plan, JSON_C_TO_STRING_PLAIN)
            << '\n';
  json_object_put(plan);
}

bool PortOpen(int port) {
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0)
    return false;
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(static_cast<uint16_t>(port));
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  const int connected =
      connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address));
  if (connected == 0) {
    close(fd);
    return true;
  }
  if (errno != EINPROGRESS) {
    close(fd);
    return false;
  }
  pollfd wait{.fd = fd, .events = POLLOUT, .revents = 0};
  const int ready = poll(&wait, 1, 200);
  int error = 0;
  socklen_t length = sizeof(error);
  const bool ok = ready > 0 &&
                  getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &length) == 0 &&
                  error == 0;
  close(fd);
  return ok;
}

std::filesystem::path ExtensionRoot() {
  std::error_code error;
  const auto self = std::filesystem::read_symlink("/proc/self/exe", error);
  if (error)
    return {};
  return self.parent_path().parent_path();
}

const char *RequiredEnv(const char *name) {
  const char *value = std::getenv(name);
  if (value == nullptr || *value == '\0')
    return nullptr;
  return value;
}

bool WriteFile(const std::filesystem::path &path, std::string_view body) {
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  if (error)
    return false;
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  if (!output)
    return false;
  output.write(body.data(), static_cast<std::streamsize>(body.size()));
  return static_cast<bool>(output);
}

bool SeedPath(const std::filesystem::path &from,
              const std::filesystem::path &to) {
  std::error_code error;
  if (std::filesystem::exists(to, error))
    return true;
  if (!std::filesystem::exists(from, error)) {
    std::cerr << "missing packaged file " << from << '\n';
    return false;
  }
  std::filesystem::create_directories(to.parent_path(), error);
  if (error) {
    std::cerr << "create " << to.parent_path() << ": " << error.message()
              << '\n';
    return false;
  }
  std::filesystem::copy(from, to,
                        std::filesystem::copy_options::recursive |
                            std::filesystem::copy_options::skip_existing,
                        error);
  if (error) {
    std::cerr << "copy " << from << " -> " << to << ": " << error.message()
              << '\n';
    return false;
  }
  return true;
}

bool SeedServer(const std::filesystem::path &root,
                const std::filesystem::path &data,
                const Settings &settings) {
  const auto packaged = root / "server";
  const std::vector<const char *> files = {
      "brewing.txt", "crafting.txt", "furnace.txt", "items.ini",
      "monsters.ini", "favicon.png"};
  for (const char *name : files) {
    if (!SeedPath(packaged / name, data / name))
      return false;
  }
  if (!SeedPath(packaged / "Prefabs", data / "Prefabs"))
    return false;
  if (!SeedPath(packaged / "Protocol", data / "Protocol"))
    return false;
  if (!SeedPath(packaged / "Plugins" / "InfoDump.lua",
                data / "Plugins" / "InfoDump.lua"))
    return false;
  if (!SeedPath(packaged / "Plugins" / "InfoReg.lua",
                data / "Plugins" / "InfoReg.lua"))
    return false;
  if (!SeedPath(packaged / "Plugins" / "Core", data / "Plugins" / "Core"))
    return false;

  std::ostringstream settings_ini;
  settings_ini << "[Authentication]\nAuthenticate="
               << (settings.authenticate ? 1 : 0)
               << "\n\n[Server]\nDescription=OneKVM Cuberite\nMaxPlayers="
               << settings.max_players << "\nPorts=" << settings.listen_port
               << "\nDefaultViewDistance=" << settings.view_distance
               << "\n\n[Worlds]\nDefaultWorld=world\n\n[WorldPaths]\nworld="
                  "world\n\n[Plugins]\nCore=1\nChatLog=0\nProtectionAreas=0\n\n"
                  "[DeadlockDetect]\nEnabled=1\nIntervalSec=30\n\n[MojangAPI]\n"
                  "NameToUUIDServer=\nUUIDToProfileServer=\n";
  if (!WriteFile(data / "settings.ini", settings_ini.str())) {
    std::cerr << "cannot write settings.ini\n";
    return false;
  }
  if (!WriteFile(data / "webadmin.ini",
                 "[WebAdmin]\nEnabled=0\nPorts=8080\n")) {
    std::cerr << "cannot write webadmin.ini\n";
    return false;
  }

  const auto world_ini = data / "world" / "world.ini";
  std::error_code error;
  if (!std::filesystem::exists(world_ini, error)) {
    std::ostringstream body;
    body << "[General]\nDimension=Overworld\nUnusedChunkCap=16\n\n"
            "[SpawnPosition]\nX=0\nY=80\nZ=0\nMaxViewDistance=8\n"
            "PregenerateDistance=0\n\n[Monsters]\nAnimalsOn=0\nTypes=\n\n"
            "[Physics]\nWaterSimulator=Vanilla\nLavaSimulator=Vanilla\nSand=1\n";
    if (!WriteFile(world_ini, body.str())) {
      std::cerr << "cannot write world.ini\n";
      return false;
    }
  }
  return true;
}

int Controller() {
  std::string error;
  const std::string input = ReadStream(std::cin);
  if (input.size() > (1U << 20)) {
    std::cerr << "controller event exceeds 1 MiB\n";
    return 1;
  }
  json_object *event = Parse(input, error);
  if (event == nullptr || !json_object_is_type(event, json_type_object)) {
    std::cerr << "invalid controller event: " << error << '\n';
    if (event != nullptr)
      json_object_put(event);
    return 1;
  }

  const std::string event_name = StringField(event, "event");
  const std::string extension_id = StringField(event, "extension_id");
  if (!extension_id.empty() && extension_id != kExtensionID) {
    std::cerr << "unexpected extension id " << extension_id << '\n';
    json_object_put(event);
    return 1;
  }

  const bool enabled = BoolField(event, "enabled", false);
  const Settings settings = SettingsFrom(Field(event, "settings"));
  if (!ValidSettings(settings)) {
    std::cerr << "runtime settings are out of range\n";
    json_object_put(event);
    return 1;
  }
  json_object *actions = json_object_new_array();

  if (event_name == "invoke") {
    const std::string method = StringField(event, "method");
    if (method != "status") {
      std::cerr << "unsupported method " << method << '\n';
      json_object_put(actions);
      json_object_put(event);
      return 1;
    }
    json_object *response = json_object_new_object();
    json_object_object_add(response, "listening",
                           json_object_new_boolean(PortOpen(settings.listen_port)));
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

  if (event_name != "enable" && event_name != "disable" &&
      event_name != "config_changed" && event_name != "reconcile") {
    std::cerr << "unsupported controller event " << event_name << '\n';
    json_object_put(actions);
    json_object_put(event);
    return 1;
  }

  if (!enabled || !settings.service_enabled || event_name == "disable") {
    json_object_array_add(actions, RemoveAllAction());
  } else {
    if (event_name == "config_changed")
      json_object_array_add(actions, RemoveAction());
    json_object_array_add(actions, EnsureAction());
  }
  PrintPlan(actions);
  json_object_put(event);
  return 0;
}

int Run() {
  const char *data_dir = RequiredEnv("ONEKVM_EXTENSION_DATA");
  const char *config_dir = RequiredEnv("ONEKVM_EXTENSION_CONFIG");
  if (data_dir == nullptr) {
    std::cerr << "ONEKVM_EXTENSION_DATA is not set\n";
    return 1;
  }
  if (config_dir == nullptr) {
    std::cerr << "ONEKVM_EXTENSION_CONFIG is not set\n";
    return 1;
  }

  const auto root = ExtensionRoot();
  if (root.empty()) {
    std::cerr << "cannot resolve extension root\n";
    return 1;
  }
  const auto binary = root / "server" / "Cuberite";
  if (!std::filesystem::is_regular_file(binary)) {
    std::cerr << "Cuberite binary is not packaged\n";
    return 1;
  }

  Settings settings;
  std::ifstream input(std::string(config_dir) + "/config.json");
  if (input) {
    std::string error;
    json_object *parsed = Parse(ReadStream(input), error);
    if (parsed == nullptr || !json_object_is_type(parsed, json_type_object)) {
      std::cerr << "invalid runtime settings: " << error << '\n';
      if (parsed != nullptr)
        json_object_put(parsed);
      return 1;
    }
    settings = SettingsFrom(parsed);
    json_object_put(parsed);
  }
  if (!ValidSettings(settings)) {
    std::cerr << "runtime settings are out of range\n";
    return 1;
  }

  const std::filesystem::path data(data_dir);
  std::error_code error;
  std::filesystem::create_directories(data, error);
  if (error) {
    std::cerr << "create data directory: " << error.message() << '\n';
    return 1;
  }
  if (!SeedServer(root, data, settings))
    return 1;
  if (chdir(data.c_str()) != 0) {
    std::cerr << "chdir " << data << ": " << std::strerror(errno) << '\n';
    return 1;
  }

  const std::string binary_path = binary.string();
  execl(binary_path.c_str(), "Cuberite", "--no-output-buffering",
        "--no-log-file", static_cast<char *>(nullptr));
  std::cerr << "exec Cuberite: " << std::strerror(errno) << '\n';
  return 1;
}

} // namespace

int main(int argc, char **argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--health")
    return 0;
  if (argc == 2 && std::string_view(argv[1]) == "--controller")
    return Controller();
  if (argc == 2 && std::string_view(argv[1]) == "--run")
    return Run();
  std::cerr << "usage: onekvm-cuberite [--health|--controller|--run]\n";
  return 2;
}
