#include "primitives.h"
#include <thread>

void SpinLock::lock() {
    while (flag.test_and_set(memory_order_acquire)) {
    }
}

void SpinLock::unlock() {
    flag.clear(memory_order_release);
}

void SpinWait::lock() {
    int attempts = 0;
    while (flag.test_and_set(memory_order_acquire)) {
        if (attempts < 16) {
            attempts++;
        } else {
            this_thread::yield();
        }
    }
}

void SpinWait::unlock() {
    flag.clear(memory_order_release);
}

Monitor::Monitor(vector<RaceChar>& result) : result(result) {
}

void Monitor::write(int id, char symbol) {
    lock_guard<mutex> lock(mtx);
    result[pos++] = {id, symbol};
    if (pos == result.size()) {
        cv.notify_one();
    }
}

void Monitor::wait() {
    unique_lock<mutex> lock(mtx);
    while (pos != result.size()) {
        cv.wait(lock);
    }
}