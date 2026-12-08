#pragma once

#include <mutex>
#include <condition_variable>

using namespace std;

enum class Priority {
    Readers = 1,
    Writers = 2
};

class ReadersWriters {
private:
    mutex mtx;
    condition_variable cv;
    Priority priority;
    int activeReaders = 0;
    int waitingReaders = 0;
    int waitingWriters = 0;
    bool activeWriter = false;

    void print_state(const char* type, int id, const char* event);

public:
    ReadersWriters(Priority priority);
    void lock_read(int id);
    void unlock_read(int id, int value);
    void lock_write(int id);
    void unlock_write(int id, int value);
};