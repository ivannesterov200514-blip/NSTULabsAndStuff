#include "product.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <cmath>

using namespace std;

int main() {
    int size, threadCount, mode;
    double K, U;
    cout << "Number of products: ";
    cin >> size;
    cout << "Number of threads: ";
    cin >> threadCount;
    cout << "Maximum total calories K: ";
    cin >> K;
    cout << "Carbohydrates limit U (strict): ";
    cin >> U;
    cout << "Data (1 - manual, 2 - random): ";
    cin >> mode;

    if (!cin || size < 0 || threadCount <= 0 || threadCount > 128 ||
        !isfinite(K) || !isfinite(U) || K < 0 || U < 0 || (mode != 1 && mode != 2)) {
        cerr << "Invalid input\n";
        return 1;
    }

    vector<Product> products;
    if (mode == 1) {
        products.resize(size);
        cout << "Enter weight, kcal/100g, proteins, fats, carbohydrates (g):\n";
        for (int i = 0; i < size; i++) {
            Product& p = products[i];
            cout << i + 1 << ": ";
            cin >> p.weight >> p.calories >> p.proteins >> p.fats >> p.carbohydrates;
            if (!cin || !isfinite(p.weight) || !isfinite(p.calories) ||
                !isfinite(p.proteins) || !isfinite(p.fats) || !isfinite(p.carbohydrates) ||
                p.weight < 0 || p.calories < 0 || p.proteins < 0 ||
                p.fats < 0 || p.carbohydrates < 0) {
                cerr << "Invalid product data\n";
                return 1;
            }
        }
    } else {
        products = generate_products(size);
    }

    auto start = chrono::steady_clock::now();
    vector<size_t> single = filter_single(products, K, U);
    auto end = chrono::steady_clock::now();
    double singleTime = chrono::duration<double, milli>(end - start).count();

    start = chrono::steady_clock::now();
    vector<size_t> parallel = filter_parallel(products, threadCount, K, U);
    end = chrono::steady_clock::now();
    double parallelTime = chrono::duration<double, milli>(end - start).count();

    cout << fixed << setprecision(6);
    cout << "\nSingle-thread time: " << singleTime << " ms\n";
    cout << "Multi-thread time: " << parallelTime << " ms\n";
    if (parallelTime > 0) {
        cout << "Speedup: " << singleTime / parallelTime << '\n';
    }
    if (single != parallel) {
        cerr << "Results do not match\n";
        return 1;
    }
    cout << "Results match: YES\n";
    cout << "Found: " << parallel.size() << " of " << products.size() << '\n';
    if (parallel.size() <= 30) {
        print_products(cout, products, parallel);
    } else {
        ofstream out("result.txt");
        if (!out) {
            cerr << "Cannot open result.txt; printing to console\n";
            print_products(cout, products, parallel);
        } else {
            print_products(out, products, parallel);
            if (!out) {
                cerr << "Error writing result.txt\n";
                return 1;
            }
            cout << "Full list saved to result.txt\n";
        }
    }
    return 0;
}
