#include <windows.h>
#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include <cstdlib>

using namespace std;

const int MAX_MSG_LEN = 20;

struct Message {
    char text[MAX_MSG_LEN];
};

// Получение имени файла (с консоли или из переменной среды)
string getFileName(const char* envVarName) {
    int choice = 0;
    while (true) {
        cout << "Выберите способ задания имени бинарного файла:\n"
            << "1. Ввести название файла с консоли\n"
            << "2. Получить название файла из переменной среды (" << envVarName << ")\n"
            << "Ваш выбор: ";
        cin >> choice;

        if (choice == 1) {
            string name;
            cout << "Введите имя бинарного файла (например, data.bin): ";
            cin >> name;
            return name;
        }
        else if (choice == 2) {
            char* buffer = nullptr;
            size_t size = 0;
            // Получаем значение переменной среды (динамически выделяет память)
            errno_t err = _dupenv_s(&buffer, &size, envVarName);
            if (err != 0 || buffer == nullptr) {
                cout << "[Ошибка] Переменная среды '" << envVarName << "' не найдена! Попробуйте снова или выберите ввод с консоли.\n\n";
                if (buffer) free(buffer);
                continue;
            }
            string name(buffer);
            free(buffer); // Обязательно освобождаем выделенную память
            cout << "Из переменной среды получено имя файла: " << name << "\n";
            return name;
        }
        else {
            cout << "Некорректный ввод. Введите 1 или 2.\n\n";
            cin.clear();
            cin.ignore(10000, '\n');
        }
    }
}

int main() {
    SetConsoleCP(1251);
    SetConsoleOutputCP(1251);

    // 1. Получаем имя файла (из консоли или из переменной среды Kudlach)
    string fileName = getFileName("Kudlach");

    int recordCount = 0;
    cout << "Введите количество записей в бинарном файле: ";
    cin >> recordCount;

    // 2. Создаем и инициализируем бинарный файл (head = 0, tail = 0 + N пустых сообщений)
    ofstream outFile(fileName, ios::binary | ios::trunc);
    if (!outFile) {
        cerr << "Ошибка создания файла!\n";
        return 1;
    }
    int head = 0;
    int tail = 0;
    outFile.write(reinterpret_cast<char*>(&head), sizeof(int));
    outFile.write(reinterpret_cast<char*>(&tail), sizeof(int));

    Message emptyMsg{};
    for (int i = 0; i < recordCount; ++i) {
        outFile.write(reinterpret_cast<char*>(&emptyMsg), sizeof(Message));
    }
    outFile.close();

    // 3. Вводим количество процессов Sender
    int senderCount = 0;
    cout << "Введите количество процессов Sender: ";
    cin >> senderCount;

    // 4. Создаем объекты синхронизации
    HANDLE hMutex = CreateMutexA(NULL, FALSE, "Lab4_FileMutex");
    HANDLE hEmptySem = CreateSemaphoreA(NULL, recordCount, recordCount, "Lab4_EmptySlots");
    HANDLE hFullSem = CreateSemaphoreA(NULL, 0, recordCount, "Lab4_FilledSlots");

    vector<HANDLE> hReadyEvents(senderCount);
    vector<PROCESS_INFORMATION> pi(senderCount);

    // 5. Запускаем процессы Sender
    for (int i = 0; i < senderCount; ++i) {
        string eventName = "Lab4_SenderReady_" + to_string(i);
        hReadyEvents[i] = CreateEventA(NULL, TRUE, FALSE, eventName.c_str());

        // Передаем через командную строку: Sender.exe <имя_файла> <индекс_события>
        string cmdLine = "Lab4_Sender.exe " + fileName + " " + to_string(i);
        vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back('\0');

        STARTUPINFOA si{};
        si.cb = sizeof(STARTUPINFOA);

        if (!CreateProcessA(
            NULL,
            cmdBuf.data(),
            NULL,
            NULL,
            FALSE,
            CREATE_NEW_CONSOLE,
            NULL,
            NULL,
            &si,
            &pi[i]
        )) {
            cerr << "Не удалось запустить Sender #" << i << ". Код ошибки: " << GetLastError() << "\n";
            return 1;
        }
    }

    // 6. Ждем сигнал готовности от всех процессов Sender
    cout << "Ожидание готовности всех процессов Sender...\n";
    WaitForMultipleObjects(senderCount, hReadyEvents.data(), TRUE, INFINITE);
    cout << "Все процессы Sender готовы к работе!\n\n";

    // 7. Цикл чтения сообщений
    while (true) {
        int action = 0;
        cout << "Выберите действие:\n"
            << "1. Прочитать сообщение из файла\n"
            << "2. Завершить работу Receiver\n"
            << "Ваш выбор: ";
        cin >> action;

        if (action == 1) {
            // Если файл пуст (hFullSem == 0), поток перейдет в ожидание
            cout << "Ожидание сообщения...\n";
            WaitForSingleObject(hFullSem, INFINITE);
            WaitForSingleObject(hMutex, INFINITE);

            // Читаем head, извлекаем сообщение и сдвигаем head по кольцу
            fstream file(fileName, ios::binary | ios::in | ios::out);
            file.seekg(0, ios::beg);
            file.read(reinterpret_cast<char*>(&head), sizeof(int));

            Message msg{};
            streamoff offset = 2 * sizeof(int) + static_cast<streamoff>(head) * sizeof(Message);
            file.seekg(offset, ios::beg);
            file.read(reinterpret_cast<char*>(&msg), sizeof(Message));

            head = (head + 1) % recordCount;
            file.seekp(0, ios::beg);
            file.write(reinterpret_cast<char*>(&head), sizeof(int));
            file.close();

            cout << ">>> Получено сообщение: " << msg.text << "\n\n";

            ReleaseMutex(hMutex);
            // Увеличиваем счетчик свободных слотов на 1
            ReleaseSemaphore(hEmptySem, 1, NULL);
        }
        else if (action == 2) {
            break;
        }
        else {
            cout << "Неверная команда!\n\n";
            cin.clear();
            cin.ignore(10000, '\n');
        }
    }

    // 8. Закрытие дескрипторов
    for (int i = 0; i < senderCount; ++i) {
        CloseHandle(hReadyEvents[i]);
        CloseHandle(pi[i].hProcess);
        CloseHandle(pi[i].hThread);
    }
    CloseHandle(hMutex);
    CloseHandle(hEmptySem);
    CloseHandle(hFullSem);

    return 0;
}
