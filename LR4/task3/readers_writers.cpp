#include "readers_writers.h"
#include <iostream>
#include <iomanip>

using namespace std;

ReadersWriters::ReadersWriters(Priority priority) : priority(priority) {
}

void ReadersWriters::print_state(const char* type, int id, const char* event) {
    cout << left << setw(6) << type << ' ' << right << setw(2) << id
         << ' ' << left << setw(8) << event << right
         << " | active R=" << setw(2) << activeReaders
         << " W=" << setw(2) << activeWriter
         << " | waiting R=" << setw(2) << waitingReaders
         << " W=" << setw(2) << waitingWriters << '\n';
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
        cout << "Reader " << right << setw(2) << id << " read:   " << setw(4) << value << '\n';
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
        cout << "Writer " << right << setw(2) << id << " wrote:  " << setw(4) << value << '\n';
        print_state("Writer", id, "finishes");
    }
    cv.notify_all();
}