#include "readers_writers.h"
#include <iostream>

using namespace std;

ReadersWriters::ReadersWriters(Priority priority) : priority(priority) {
}

void ReadersWriters::print_state(const char* type, int id, const char* event) {
    cout << type << ' ' << id << ' ' << event
         << " | active R=" << activeReaders << " W=" << activeWriter
         << " | waiting R=" << waitingReaders << " W=" << waitingWriters << '\n';
}

void ReadersWriters::lock_read(int id) {
    unique_lock<mutex> lock(mtx);
    waitingReaders++;
    print_state("Reader", id, "waits");
    cv.wait(lock, [this]() {
        return !activeWriter &&
               (priority == Priority::Readers || waitingWriters == 0);
    });
    waitingReaders--;
    activeReaders++;
    print_state("Reader", id, "starts");
}

void ReadersWriters::unlock_read(int id, int value) {
    {
        lock_guard<mutex> lock(mtx);
        activeReaders--;
        cout << "Reader " << id << " read: " << value << '\n';
        print_state("Reader", id, "finishes");
    }
    cv.notify_all();
}

void ReadersWriters::lock_write(int id) {
    unique_lock<mutex> lock(mtx);
    waitingWriters++;
    print_state("Writer", id, "waits");
    cv.wait(lock, [this]() {
        return !activeWriter && activeReaders == 0 &&
               (priority == Priority::Writers || waitingReaders == 0);
    });
    waitingWriters--;
    activeWriter = true;
    print_state("Writer", id, "starts");
}

void ReadersWriters::unlock_write(int id, int value) {
    {
        lock_guard<mutex> lock(mtx);
        activeWriter = false;
        cout << "Writer " << id << " wrote: " << value << '\n';
        print_state("Writer", id, "finishes");
    }
    cv.notify_all();
}