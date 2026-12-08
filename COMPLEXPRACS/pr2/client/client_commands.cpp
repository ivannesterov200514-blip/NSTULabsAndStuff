#include "client_commands.h"
#include "codec.h"
#include "commands.h"
#include <iostream>
#include <fstream>
#include <cstdlib>
#include <stdexcept>
#include <ctime>
#include <iomanip>
#include <sstream>

using namespace std;

bool sendRequest(int client_sc, const Frame& request, Frame& response);

bool parseCommand(const string& commandText, Command& command) {
    if (commandText == "hello") command = Command::Hello;
    else if (commandText == "auth") command = Command::Auth;
    else if (commandText == "ping") command = Command::Ping;
    else if (commandText == "quit") command = Command::Quit;
    else if (commandText == "create") command = Command::Create;
    else if (commandText == "get") command = Command::Get;
    else if (commandText == "list") command = Command::List;
    else if (commandText == "start-next") command = Command::StartNext;
    else if (commandText == "complete") command = Command::Complete;
    else if (commandText == "fail") command = Command::Fail;
    else if (commandText == "cancel") command = Command::Cancel;
    else if (commandText == "stats") command = Command::Stats;
    else return false;

    return true;
}

void printCommands() {
    cout << "Доступные команды (или help, чтобы увидеть эту справку):" << endl;
    cout << "  ping, auth, create, get, list, start-next, complete, fail, cancel, stats, quit" << endl;
    cout << "  create --type <type> --priority <0-100> --payload <text>" << endl;
    cout << "  В shell текст с пробелами заключайте в кавычки: --payload \"send report\"" << endl;
    cout << "  get <id>" << endl;
    cout << "  list [--status <status>]" << endl;
    cout << "  complete <id>" << endl;
    cout << "  fail <id> --error <text>" << endl;
    cout << "  cancel <id>" << endl;
    cout << "  auth --token-file <path> или auth (токен)" << endl;
}

string parseTaskId(const string& idText) {
    if (idText.empty() || idText[0] == '-') {
        throw invalid_argument("Некорректный ID");
    }

    size_t pos = 0;
    uint64_t id = stoull(idText, &pos);

    if (pos != idText.size() || id == 0) {
        throw invalid_argument("Некорректный ID");
    }

    return idText;
}

uint8_t parseStatus(const string& status) {
    if (status == "queued") return 1;
    if (status == "running") return 2;
    if (status == "completed") return 3;
    if (status == "failed") return 4;
    if (status == "cancelled") return 5;

    throw invalid_argument("Некорректный статус");
}

string statusToString(uint8_t status) {
    switch (status) {
        case 1: return "queued";
        case 2: return "running";
        case 3: return "completed";
        case 4: return "failed";
        case 5: return "cancelled";
        default: throw invalid_argument("Некорректный статус");
    }
}

string formatTime(uint64_t timestampMs) {
    time_t timestamp = static_cast<time_t>(timestampMs / 1000);
    tm timeInfo{};

    if (localtime_r(&timestamp, &timeInfo) == nullptr) return "Invalid time";

    ostringstream result;
    result << put_time(&timeInfo, "%d.%m.%Y %H:%M:%S");

    return result.str();
}

void printTask(const WireTask& task) {
    cout << "ID: " << task.id << "\nType: " << task.type << "\nPayload: " << task.payload
         << "\nPriority: " << static_cast<int>(task.priority) << "\nStatus: " << statusToString(task.status)
         << "\nCreated At: " << formatTime(task.created_at) << "\nUpdated At: " << formatTime(task.updated_at)
         << "\nError: " << task.error << endl;
}

void printTaskShort(const WireTask& task) {
    cout << "[ID: " << task.id << "] " << "[Type: " << task.type << "] "
         << "[Priority: " << static_cast<int>(task.priority) << "] "
         << "[Status: " << statusToString(task.status) << "]" << endl;
}

string readToken(const vector<string>& args) {
    if (args.empty()) {
        const char* value = getenv("TASKCTL_TOKEN");

        if (value == nullptr || value[0] == '\0') {
            throw invalid_argument("Не указан токен: используйте --token-file или TASKCTL_TOKEN");
        }

        return string(value);
    }

    if (args.size() != 2 || args[0] != "--token-file") {
        throw invalid_argument("Команда: auth --token-file <path>");
    }

    ifstream tokenFile(args[1]);

    if (!tokenFile.is_open()) {
        throw invalid_argument("Не удалось открыть файл токена");
    }

    string token;

    while (getline(tokenFile, token)) {
        if (!token.empty() && token.back() == '\r') token.pop_back();
        if (token.empty() || token[0] == '#') continue;
        return token;
    }

    throw invalid_argument("Файл токена пуст");
}

bool executeCommand(int client_sc, Command command, const vector<string>& args, uint64_t& request_id) {
    try {
        uint64_t next_id = request_id + 1;
        Frame request;

        switch (command) {
            case Command::Hello: {
                throw invalid_argument("HELLO выполняется автоматически при подключении");
            }

            case Command::Ping: {
                if (!args.empty()) throw invalid_argument("Команда: ping");
                request = makePingRequest(next_id);
                break;
            }

            case Command::Quit: {
                if (!args.empty()) throw invalid_argument("Команда: quit");
                request = makeQuitRequest(next_id);
                break;
            }

            case Command::Auth: {
                string token = readToken(args);
                request = makeAuthRequest(next_id, token);
                break;
            }

            case Command::Create: {
                string type, priorityText, payload;
                bool typ = false, prior = false, load = false;

                for (size_t i = 0; i < args.size(); i += 2) {
                    if (i + 1 >= args.size()) {
                        throw invalid_argument("Не указано значение параметра");
                    }

                    string flag = args[i];
                    string value = args[i + 1];

                    if (flag == "--type") {
                        type = value;
                        typ = true;
                    }
                    else if (flag == "--priority") {
                        priorityText = value;
                        prior = true;
                    }
                    else if (flag == "--payload") {
                        payload = value;
                        load = true;
                    }
                    else {
                        throw invalid_argument("Неизвестный параметр: " + flag);
                    }
                }

                if (!typ || !prior || !load) {
                    throw invalid_argument("Не указаны все параметры");
                }

                size_t pos = 0;
                int priority = stoi(priorityText, &pos);

                if (pos != priorityText.size() || priority < 0 || priority > 100) {
                    throw invalid_argument("Неверное значение приоритета (от 0 до 100)");
                }

                request = makeCreateRequest(next_id, type, static_cast<uint8_t>(priority), payload);
                break;
            }

            case Command::Get: {
                if (args.size() != 1) throw invalid_argument("Команда: get <id>");
                request = makeGetRequest(next_id, parseTaskId(args[0]));
                break;
            }

            case Command::List: {
                if (args.empty()) {
                    request = makeListRequest(next_id, false, 0);
                }
                else if (args.size() == 2 && args[0] == "--status") {
                    request = makeListRequest(next_id, true, parseStatus(args[1]));
                }
                else {
                    throw invalid_argument("Команда: list [--status <status>]");
                }
                break;
            }

            case Command::StartNext: {
                if (!args.empty()) throw invalid_argument("Команда: start-next");
                request = makeStartNextRequest(next_id);
                break;
            }

            case Command::Complete: {
                if (args.size() != 1) throw invalid_argument("Команда: complete <id>");
                request = makeCompleteRequest(next_id, parseTaskId(args[0]));
                break;
            }

            case Command::Fail: {
                if (args.size() != 3 || args[1] != "--error") {
                    throw invalid_argument("Команда: fail <id> --error <text>");
                }

                request = makeFailRequest(next_id, parseTaskId(args[0]), args[2]);
                break;
            }

            case Command::Cancel: {
                if (args.size() != 1) throw invalid_argument("Команда: cancel <id>");
                request = makeCancelRequest(next_id, parseTaskId(args[0]));
                break;
            }

            case Command::Stats: {
                if (!args.empty()) throw invalid_argument("Команда: stats");
                request = makeStatsRequest(next_id);
                break;
            }

            default:
                throw invalid_argument("Неизвестная команда");
        }

        request_id = next_id;
        Frame response;

        if (!sendRequest(client_sc, request, response)) return false;

        size_t pos = 0;

        switch (command) {
            case Command::Ping: {
                if (!response.payload.empty()) throw invalid_argument("Некорректный PING response");
                cout << "PING successful" << endl;
                break;
            }

            case Command::Quit: {
                if (!response.payload.empty()) throw invalid_argument("Некорректный QUIT response");
                cout << "Соединение закрыто" << endl;
                break;
            }

            case Command::Auth: {
                if (!response.payload.empty()) throw invalid_argument("Некорректный AUTH response");
                cout << "AUTH successful" << endl;
                break;
            }

            case Command::Create: {
                string id = readShortString(response.payload, pos);
                cout << "Задача создана. ID: " << id << endl;
                break;
            }

            case Command::Get: {
                WireTask task = readTask(response.payload, pos);
                printTask(task);
                break;
            }

            case Command::List: {
                uint32_t count = readU32(response.payload, pos);

                if (count == 0) cout << "Задачи не найдены" << endl;

                for (uint32_t i = 0; i < count; i++) {
                    WireTask task = readTask(response.payload, pos);
                    printTaskShort(task);
                }
                break;
            }

            case Command::StartNext: {
                WireTask task = readTask(response.payload, pos);
                cout << "Задача запущена: ";
                printTaskShort(task);
                break;
            }

            case Command::Complete: {
                WireTask task = readTask(response.payload, pos);
                cout << "Задача " << task.id << " успешно завершена!" << endl;
                break;
            }

            case Command::Fail: {
                WireTask task = readTask(response.payload, pos);
                cout << "Задача " << task.id << " завершена с ошибкой: " << task.error << endl;
                break;
            }

            case Command::Cancel: {
                WireTask task = readTask(response.payload, pos);
                cout << "Задача " << task.id << " отменена" << endl;
                break;
            }

            case Command::Stats: {
                uint64_t total = readU64(response.payload, pos);
                uint64_t queued = readU64(response.payload, pos);
                uint64_t running = readU64(response.payload, pos);
                uint64_t completed = readU64(response.payload, pos);
                uint64_t failed = readU64(response.payload, pos);
                uint64_t cancelled = readU64(response.payload, pos);
                bool has_max_priority = readBool(response.payload, pos);
                int max_priority = -1;

                if (has_max_priority) max_priority = readU8(response.payload, pos);

                cout << "[Статистика]\n    Total: " << total << "\n    Running: " << running
                     << "\n    Queued: " << queued << "\n    Completed: " << completed
                     << "\n    Cancelled: " << cancelled << "\n    Failed: " << failed
                     << "\n    Max priority: " << max_priority << endl;
                break;
            }

            default:
                throw invalid_argument("Неизвестная команда");
        }

        if (pos != response.payload.size()) {
            throw invalid_argument("Некорректная длина ответа сервера");
        }

        return true;
    }
    catch (const exception& e) {
        cerr << "Ошибка: " << e.what() << endl;
        return false;
    }
}
