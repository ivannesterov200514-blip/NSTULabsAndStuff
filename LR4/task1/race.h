#pragma once

#include "primitives.h"
#include <string>

using namespace std;

enum class Method {
    Mutex, Semaphore, Barrier, SpinLock, SpinWait, Monitor
};

const char* method_name(Method method);
vector<string> generate_data(int threadCount, int symbolCount);
vector<RaceChar> run_race(const vector<string>& data, Method method);
bool check_race(const vector<string>& data, const vector<RaceChar>& result);
void print_race(const vector<string>& data, const vector<RaceChar>& result);