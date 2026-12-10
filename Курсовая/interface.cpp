#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include "header.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {

constexpr char utf8Bom[] = "\xef\xbb\xbf";
constexpr std::size_t utf8BomLength = sizeof(utf8Bom) - 1;

std::string trim(const std::string& value) {
    constexpr char spaces[] = " \t\r\n";
    const auto first = value.find_first_not_of(spaces);
    if (first == std::string::npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(spaces) - first + 1);
}

bool readLine(std::string& line) {
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(input, &mode) && (mode & ENABLE_LINE_INPUT)) {
        // ReadConsoleW читает кириллицу без привязки к кодовой странице ввода.
        std::cout.flush();
        std::wstring wide;
        wchar_t buffer[256];
        DWORD count = 0;
        // Длинное описание может не поместиться в буфер за один вызов.
        do {
            if (!ReadConsoleW(input, buffer, 256, &count, nullptr) || count == 0) {
                return false;
            }
            wide.append(buffer, count);
        } while (wide.back() != L'\n');
        wide.pop_back();
        if (!wide.empty() && wide.back() == L'\r') {
            wide.pop_back();
        }
        if (wide == L"\x1a") {
            return false;
        }
        line.clear();
        if (!wide.empty()) {
            const int length = static_cast<int>(wide.size());
            // Сначала узнаём размер строки в UTF-8, затем записываем её в line.
            const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), length,
                                                  nullptr, 0, nullptr, nullptr);
            if (bytes == 0) {
                return false;
            }
            line.resize(bytes);
            return WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, line.data(),
                                       bytes, nullptr, nullptr) == bytes;
        }
        return true;
    }
#endif
    if (!std::getline(std::cin, line)) {
        return false;
    }
    // При перенаправлении ввода метка UTF-8 может стоять перед первым пунктом меню.
    static bool firstLine = true;
    if (firstLine && line.compare(0, utf8BomLength, utf8Bom) == 0) {
        line.erase(0, utf8BomLength);
    }
    firstLine = false;
    return true;
}

bool validUtf8(const std::string& text) {
    std::uint32_t codePoint = 0;
    // У каждого размера последовательности свой минимум. Так отсеиваем слишком длинную запись символа.
    std::uint32_t minimum = 0;
    int remaining = 0;
    for (unsigned char byte : text) {
        if (remaining != 0) {
            // У байтов продолжения первые два бита всегда 10.
            if ((byte & 0xc0) != 0x80) {
                return false;
            }
            codePoint = (codePoint << 6) | (byte & 0x3f);
            if (--remaining == 0 &&
                (codePoint < minimum || codePoint > 0x10ffff ||
                 (codePoint >= 0xd800 && codePoint <= 0xdfff))) {
                return false;
            }
        } else if (byte >= 0xc2 && byte <= 0xdf) {
            codePoint = byte & 0x1f;
            minimum = 0x80;
            remaining = 1;
        } else if (byte >= 0xe0 && byte <= 0xef) {
            codePoint = byte & 0x0f;
            minimum = 0x800;
            remaining = 2;
        } else if (byte >= 0xf0 && byte <= 0xf4) {
            codePoint = byte & 0x07;
            minimum = 0x10000;
            remaining = 3;
        } else if (byte == 0 || byte >= 0x80) {
            return false;
        }
    }
    return remaining == 0;
}

bool parseInt(const std::string& text, int& number) {
    if (text.empty() || (text[0] != '-' && (text[0] < '0' || text[0] > '9'))) {
        return false;
    }
    std::size_t read = 0;
    try {
        number = std::stoi(text, &read);
        // stoi читает числовое начало строки. Проверка отсекает ввод вроде 12abc
        return read == text.size();
    } catch (const std::invalid_argument&) {
        return false;
    } catch (const std::out_of_range&) {
        return false;
    }
}

// Порядок Field совпадает с порядком колонок в файле и подсказок при ручном вводе.
enum class Field { Id, Description, Arrival, Duration, Urgency };
constexpr std::array<const char*, 5> fieldLabels = {
    "ID", "Описание", "Время поступления", "Длительность",
    "Срочность (0 — обычная, 1 — срочная)"
};
constexpr char backCommand[] = ":назад";
constexpr char fileName[] = "requests.txt";

using Fields = std::array<std::string, fieldLabels.size()>;

std::string setField(Request& request, Field field, const std::string& value,
                     const Requests& requests) {
    int number = 0;
    switch (field) {
        case Field::Id:
            if (!parseInt(value, number) || number <= 0) {
                return "ID должен быть положительным целым числом.";
            }
            // При редактировании черновик уже есть в списке, поэтому его старый ID можно оставить
            if (number != request.id) {
                for (const Request& existing : requests) {
                    if (existing.id == number) {
                        return "Этот ID уже использован.";
                    }
                }
                request.id = number;
            }
            break;
        case Field::Description:
            if (value.empty() || value.find(';') != std::string::npos) {
                return "Введите непустое описание без точки с запятой.";
            }
            if (!validUtf8(value)) {
                return "Описание должно содержать корректный текст в UTF-8.";
            }
            request.description = value;
            break;
        case Field::Arrival:
            if (!parseInt(value, number) || number < 0) {
                return "Время поступления должно быть целым числом от 0.";
            }
            request.arrival = number;
            break;
        case Field::Duration:
            if (!parseInt(value, number) || number <= 0) {
                return "Длительность должна быть положительным целым числом.";
            }
            request.duration = number;
            break;
        case Field::Urgency:
            if (value != "0" && value != "1") {
                return "Срочность должна быть 0 или 1.";
            }
            request.urgent = value == "1";
            break;
    }
    return {};
}

bool splitFields(const std::string& line, Fields& fields) {
    std::size_t start = 0;
    for (std::size_t i = 0; i < fields.size() - 1; ++i) {
        const auto separator = line.find(';', start);
        if (separator == std::string::npos) {
            return false;
        }
        fields[i] = trim(line.substr(start, separator - start));
        start = separator + 1;
    }
    fields.back() = trim(line.substr(start));
    return line.find(';', start) == std::string::npos;
}

bool loadFile(Requests& output) {
    std::ifstream file(fileName, std::ios::binary);
    if (!file) {
        std::cout << "Не удалось открыть " << fileName
                  << ". Проверьте, что файл есть в рабочей папке и доступен для чтения.\n";
        std::error_code error;
        const auto directory = std::filesystem::current_path(error);
        if (!error) {
            std::cout << "Рабочая папка: " << directory.u8string() << '\n';
        }
        return false;
    }

    // Собираем заявки отдельно. Ошибка в любой строке отменяет загрузку всего набора.
    Requests requests;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (lineNumber == 1 && line.compare(0, utf8BomLength, utf8Bom) == 0) {
            line.erase(0, utf8BomLength);
        }
        if (trim(line).empty()) {
            continue;
        }

        Fields fields;
        Request request{};
        std::string error;
        if (splitFields(line, fields)) {
            for (std::size_t i = 0; i < fields.size() && error.empty(); ++i) {
                error = setField(request, static_cast<Field>(i), fields[i], requests);
            }
        } else {
            error = "Ожидается ровно пять полей, разделённых точкой с запятой.";
        }
        if (!error.empty()) {
            std::cout << fileName << ", строка " << lineNumber << ": " << error << '\n';
            return false;
        }
        requests.push_back(request);
    }
    if (file.bad() || !file.eof()) {
        std::cout << "Ошибка чтения " << fileName << ".\n";
        return false;
    }
    output.swap(requests);
    return true;
}

bool readRequests(Requests& output) {
    Requests drafts;
    // В drafts лежат разобранные значения, а в savedValues - их вид при вводе, например 001.
    std::vector<Fields> savedValues;
    // До первого ввода количества используем -1, потому что 0 означает пустой набор.
    int count = -1;
    std::size_t requestIndex = 0;
    std::size_t fieldIndex = 0;
    bool enteringCount = true;
    std::string line;

    std::cout << "\nВведите " << backCommand << ", чтобы вернуться на шаг назад.\n"
              << "Если рядом с полем показано [значение], Enter оставит его.\n";

    while (true) {
        if (enteringCount) {
            std::cout << "\nКоличество заявок";
            if (count >= 0) {
                std::cout << " [" << count << ']';
            }
            std::cout << " (" << backCommand << " - в главное меню): ";
            if (!readLine(line) || trim(line) == backCommand) {
                return false;
            }
            const auto value = trim(line);
            if (!value.empty() || count < 0) {
                int number = 0;
                if (!parseInt(value, number) || number < 0) {
                    std::cout << "Введите целое число от 0.\n";
                    continue;
                }
                count = number;
                const auto size = static_cast<std::size_t>(count);
                if (drafts.size() > size) {
                    // При уменьшении количества убираем и черновики, и их сохранённые поля.
                    drafts.resize(size);
                    savedValues.resize(size);
                }
            }
            if (count == 0) {
                output.clear();
                return true;
            }
            enteringCount = false;
            continue;
        }

        // За последней заявкой даём возможность поправить поля перед запуском.
        if (requestIndex == static_cast<std::size_t>(count)) {
            std::cout << "\nВведено заявок: " << count << ".\n"
                      << "Enter - перейти к выбору режима, " << backCommand
                      << " — исправить данные: ";
            if (!readLine(line)) {
                return false;
            }
            const auto value = trim(line);
            if (value.empty()) {
                output.swap(drafts);
                return true;
            }
            if (value == backCommand) {
                --requestIndex;
                fieldIndex = fieldLabels.size() - 1;
            } else {
                std::cout << "Нажмите Enter или введите " << backCommand << ".\n";
            }
            continue;
        }

        if (requestIndex == drafts.size()) {
            drafts.push_back(Request{});
            savedValues.emplace_back();
        }
        auto& savedValue = savedValues[requestIndex][fieldIndex];
        std::cout << "\nЗаявка " << requestIndex + 1 << " из " << count
                  << ", поле " << fieldIndex + 1 << " из " << fieldLabels.size()
                  << " — " << fieldLabels[fieldIndex];
        if (!savedValue.empty()) {
            std::cout << " [" << savedValue << ']';
        }
        std::cout << ": ";
        if (!readLine(line)) {
            return false;
        }
        const auto value = trim(line);
        if (value == backCommand) {
            if (fieldIndex > 0) {
                --fieldIndex;
            } else if (requestIndex > 0) {
                // С первого поля возвращаемся к последнему полю предыдущей заявки.
                --requestIndex;
                fieldIndex = fieldLabels.size() - 1;
            } else {
                enteringCount = true;
            }
            continue;
        }
        // Enter оставляет прежнее значение только в уже заполненном поле.
        if (!value.empty() || savedValue.empty()) {
            const auto error = setField(drafts[requestIndex], static_cast<Field>(fieldIndex),
                                        value, drafts);
            if (!error.empty()) {
                std::cout << error << " Повторите ввод этого поля.\n";
                continue;
            }
            savedValue = value;
        }
        if (++fieldIndex == fieldLabels.size()) {
            ++requestIndex;
            fieldIndex = 0;
        }
    }
}

void showFinalReport(const Simulation& simulation) {
    simulation.printReport();
#ifdef _WIN32
    // Пауза удерживает окно при запуске двойным щелчком
    DWORD inputMode = 0;
    DWORD outputMode = 0;
    if (GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &inputMode) &&
        GetConsoleMode(GetStdHandle(STD_OUTPUT_HANDLE), &outputMode)) {
        std::cout << "\nНажмите Enter, чтобы закрыть программу: ";
        std::string line;
        while (readLine(line) && !trim(line).empty()) {
            std::cout << "Для выхода нажмите Enter: ";
        }
    }
#endif
}

bool selectRequests(Requests& requests) {
    std::string line;
    while (true) {
        std::cout << "\n1 - ввести заявки с клавиатуры\n2 - загрузить " << fileName
                  << " из рабочей папки\n0 — выход\nВыбор: ";
        if (!readLine(line)) {
            return false;
        }
        const std::string choice = trim(line);
        if (choice == "0") {
            return false;
        }
        if (choice == "1") {
            if (readRequests(requests)) {
                return true;
            }
        } else if (choice == "2") {
            if (loadFile(requests)) {
                std::cout << "Загружено заявок: " << requests.size() << ".\n";
                return true;
            }
        } else {
            std::cout << "Выберите 0, 1 или 2.\n";
        }
    }
}

bool selectMode(bool& manualStep) {
    std::string line;
    while (true) {
        std::cout << "\n1 - пошаговый режим\n2 - обработать весь набор\n0 - выход\nВыбор: ";
        if (!readLine(line)) {
            return false;
        }
        const std::string choice = trim(line);
        if (choice == "0") {
            return false;
        }
        if (choice == "1" || choice == "2") {
            manualStep = choice == "1";
            return true;
        }
        std::cout << "Выберите 0, 1 или 2.\n";
    }
}

void runSimulation(Simulation& simulation) {
    if (simulation.finished()) {
        simulation.printStatus();
        showFinalReport(simulation);
        return;
    }

    bool manualStep = false;
    if (!selectMode(manualStep)) {
        return;
    }

    std::string line;
    while (!simulation.finished()) {
        if (manualStep) {
            std::cout << "\nEnter - следующий такт, 0 - выход: ";
            if (!readLine(line)) {
                return;
            }
            const std::string choice = trim(line);
            if (choice == "0") {
                return;
            }
            if (!choice.empty()) {
                std::cout << "Нажмите Enter или введите 0.\n";
                continue;
            }
        }
        simulation.step();
    }
    showFinalReport(simulation);
}

} // namespace

int runApplication() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::cout << "Моделирование обработки заявок\n";
    Requests requests;
    if (selectRequests(requests)) {
        Simulation simulation(requests);
        runSimulation(simulation);
    }
    return 0;
}
