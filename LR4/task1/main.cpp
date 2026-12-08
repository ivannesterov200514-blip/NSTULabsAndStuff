#include "race.h"
#include <iostream>
#include <chrono>
#include <iomanip>
#include <utility>

using namespace std;

int main() {
    int threadCount, symbolCount;
    cout << "Number of threads: ";
    cin >> threadCount;
    cout << "Number of symbols per thread: ";
    cin >> symbolCount;
    if (!cin || threadCount <= 0 || threadCount > 128 || symbolCount <= 0) {
        cerr << "Invalid input (1-128 threads, positive symbol count)\n";
        return 1;
    }

    vector<string> data = generate_data(threadCount, symbolCount);
    if (symbolCount <= 40) {
        for (int i = 0; i < threadCount; i++) {
            cout << "Thread " << i + 1 << ": " << data[i] << '\n';
        }
    }

    cout << fixed << setprecision(3);
    const int runs = 3;
    for (int i = 0; i < 6; i++) {
        Method method = static_cast<Method>(i);
        double time = 0;
        vector<RaceChar> result;
        for (int j = 0; j < runs; j++) {
            auto start = chrono::steady_clock::now();
            vector<RaceChar> current = run_race(data, method);
            auto end = chrono::steady_clock::now();
            time += chrono::duration<double, milli>(end - start).count();
            if (!check_race(data, current)) {
                cerr << "Race error: " << method_name(method) << '\n';
                return 1;
            }
            if (j + 1 == runs) {
                result = move(current);
            }
        }
        cout << '\n' << method_name(method) << '\n';
        print_race(data, result);
        cout << "Symbols: " << result.size() << "; check: OK\n";
        cout << "Average time (" << runs << " runs): " << time / runs << " ms\n";
    }
    return 0;
}