#include "readers_writers.h"
#include <iostream>
#include <thread>
#include <vector>
#include <barrier>
#include <chrono>
#include <functional>

using namespace std;

void reader(int id, int count, ReadersWriters& rw, int& value,
            barrier<>& start) {
    start.arrive_and_wait();
    for (int i = 0; i < count; i++) {
        rw.lock_read(id);
        int current = value;
        this_thread::sleep_for(chrono::milliseconds(20));
        rw.unlock_read(id, current);
        this_thread::sleep_for(chrono::milliseconds(5));
    }
}

void writer(int id, int count, ReadersWriters& rw, int& value,
            barrier<>& start) {
    start.arrive_and_wait();
    for (int i = 0; i < count; i++) {
        rw.lock_write(id);
        value++;
        this_thread::sleep_for(chrono::milliseconds(20));
        rw.unlock_write(id, value);
        this_thread::sleep_for(chrono::milliseconds(5));
    }
}

int main() {
    int readers, writers, count, mode;
    cout << "Number of readers: ";
    cin >> readers;
    cout << "Number of writers: ";
    cin >> writers;
    cout << "Operations per thread: ";
    cin >> count;
    cout << "Priority (1 - readers, 2 - writers): ";
    cin >> mode;
    if (!cin || readers < 0 || readers > 64 || writers < 0 || writers > 64 ||
        readers + writers == 0 || count <= 0 || count > 100 ||
        (mode != 1 && mode != 2)) {
        cerr << "Invalid input\n";
        return 1;
    }

    ReadersWriters rw(static_cast<Priority>(mode));
    barrier<> start(readers + writers);
    vector<thread> threads;
    threads.reserve(readers + writers);
    int value = 0;

    cout << "\nPriority: " << (mode == 1 ? "Readers" : "Writers") << '\n';
    for (int i = 0; i < readers; i++) {
        threads.emplace_back(reader, i + 1, count, ref(rw), ref(value), ref(start));
    }
    for (int i = 0; i < writers; i++) {
        threads.emplace_back(writer, i + 1, count, ref(rw), ref(value), ref(start));
    }
    for (thread& t : threads) {
        t.join();
    }

    cout << "\nFinal value: " << value << '\n';
    cout << "Expected value: " << writers * count << '\n';
    cout << "Check: " << (value == writers * count ? "OK" : "FAILED") << '\n';
    return value == writers * count ? 0 : 1;
}