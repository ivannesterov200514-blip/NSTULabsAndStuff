#pragma once

#include <atomic>
#include <mutex>
#include <condition_variable>
#include <vector>
#include <cstddef>

using namespace std;

struct RaceChar {
    int id;
    char symbol;
};

class SpinLock {
private:
    atomic_flag flag = ATOMIC_FLAG_INIT;

public:
    void lock();
    void unlock();
};

class SpinWait {
private:
    atomic_flag flag = ATOMIC_FLAG_INIT;

public:
    void lock();
    void unlock();
};

class Monitor {
private:
    vector<RaceChar>& result;
    size_t pos = 0;
    mutex mtx;
    condition_variable cv;

public:
    Monitor(vector<RaceChar>& result);
    void write(int id, char symbol);
    void wait();
};
