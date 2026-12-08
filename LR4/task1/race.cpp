#include "race.h"
#include <iostream>
#include <random>
#include <thread>
#include <semaphore>
#include <barrier>
#include <algorithm>

const char* method_name(Method method) {
    switch (method) {
        case Method::Mutex: return "Mutex";
        case Method::Semaphore: return "Semaphore";
        case Method::Barrier: return "Barrier";
        case Method::SpinLock: return "SpinLock";
        case Method::SpinWait: return "SpinWait";
        case Method::Monitor: return "Monitor";
    }
    return "Unknown";
}

vector<string> generate_data(int threadCount, int symbolCount) {
    mt19937 gen(18);
    uniform_int_distribution<int> dist(32, 126);
    vector<string> data(threadCount);
    for (int i = 0; i < threadCount; i++) {
        data[i].reserve(symbolCount);
        for (int j = 0; j < symbolCount; j++) {
            data[i] += static_cast<char>(dist(gen));
        }
    }
    return data;
}

vector<RaceChar> run_race(const vector<string>& data, Method method) {
    int threadCount = static_cast<int>(data.size());
    size_t symbolCount = data[0].size();
    vector<RaceChar> result(data.size() * symbolCount);
    vector<thread> threads;
    threads.reserve(threadCount);

    size_t pos = 0;
    atomic<size_t> atomicPos(0);
    mutex mtx;
    binary_semaphore sem(1);
    barrier start(threadCount);
    barrier round(threadCount);
    SpinLock spinLock;
    SpinWait spinWait;
    Monitor monitor(result);

    for (int i = 0; i < threadCount; i++) {
        threads.emplace_back([&, i]() {
            start.arrive_and_wait();
            for (char symbol : data[i]) {
                switch (method) {
                    case Method::Mutex: {
                        lock_guard<mutex> lock(mtx);
                        result[pos++] = {i, symbol};
                        break;
                    }
                    case Method::Semaphore: {
                        sem.acquire();
                        result[pos++] = {i, symbol};
                        sem.release();
                        break;
                    }
                    case Method::Barrier: {
                        size_t index = atomicPos.fetch_add(1, memory_order_relaxed);
                        result[index] = {i, symbol};
                        round.arrive_and_wait();
                        break;
                    }
                    case Method::SpinLock: {
                        lock_guard<SpinLock> lock(spinLock);
                        result[pos++] = {i, symbol};
                        break;
                    }
                    case Method::SpinWait: {
                        lock_guard<SpinWait> lock(spinWait);
                        result[pos++] = {i, symbol};
                        break;
                    }
                    case Method::Monitor: {
                        monitor.write(i, symbol);
                        break;
                    }
                }
            }
        });
    }

    if (method == Method::Monitor) {
        monitor.wait();
    }
    for (thread& t : threads) {
        t.join();
    }
    return result;
}

bool check_race(const vector<string>& data, const vector<RaceChar>& result) {
    vector<size_t> positions(data.size(), 0);
    for (const RaceChar& item : result) {
        if (item.id < 0 || static_cast<size_t>(item.id) >= data.size()) {
            return false;
        }
        if (positions[item.id] >= data[item.id].size()) {
            return false;
        }
        if (item.symbol != data[item.id][positions[item.id]]) {
            return false;
        }
        positions[item.id]++;
    }
    for (size_t i = 0; i < data.size(); i++) {
        if (positions[i] != data[i].size()) {
            return false;
        }
    }
    return true;
}

void print_race(const vector<string>& data, const vector<RaceChar>& result) {
    size_t count = min(result.size(), size_t(80));
    cout << "Race (thread:ASCII symbol): ";
    for (size_t i = 0; i < count; i++) {
        cout << result[i].id + 1 << ":'" << result[i].symbol << "' ";
    }
    if (count < result.size()) {
        cout << "...";
    }
    cout << '\n';

    vector<size_t> written(data.size(), 0);
    cout << "Finish order: ";
    for (const RaceChar& item : result) {
        written[item.id]++;
        if (written[item.id] == data[item.id].size()) {
            cout << item.id + 1 << ' ';
        }
    }
    cout << '\n';
}