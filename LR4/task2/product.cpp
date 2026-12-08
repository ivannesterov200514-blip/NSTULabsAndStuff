#include "product.h"
#include <random>
#include <thread>
#include <functional>
#include <iostream>
#include <iomanip>

vector<Product> generate_products(int size) {
    mt19937 gen(18);
    uniform_int_distribution<int> weight(10, 500);
    uniform_int_distribution<int> calories(20, 500);
    uniform_int_distribution<int> proteins(0, 30);
    uniform_int_distribution<int> fats(0, 30);
    uniform_int_distribution<int> carbohydrates(0, 80);

    vector<Product> products(size);
    for (int i = 0; i < size; i++) {
        products[i].weight = weight(gen);
        products[i].calories = calories(gen);
        products[i].proteins = proteins(gen);
        products[i].fats = fats(gen);
        products[i].carbohydrates = carbohydrates(gen);
    }
    return products;
}

double total_calories(const Product& product) {
    return product.weight * product.calories / 100.0;
}

void filter_range(const vector<Product>& products, size_t start, size_t end,
                  double K, double U, vector<size_t>& result) {
    for (size_t i = start; i < end; i++) {
        if (total_calories(products[i]) <= K && products[i].carbohydrates < U) {
            result.push_back(i);
        }
    }
}

vector<size_t> filter_single(const vector<Product>& products, double K, double U) {
    vector<size_t> result;
    filter_range(products, 0, products.size(), K, U, result);
    return result;
}

vector<size_t> filter_parallel(const vector<Product>& products, int threadCount,
                               double K, double U) {
    vector<thread> threads;
    threads.reserve(threadCount);
    vector<vector<size_t>> parts(threadCount);
    size_t size = products.size();
    for (int i = 0; i < threadCount; i++) {
        size_t start = i * size / threadCount;
        size_t end = (i + 1) * size / threadCount;
        threads.emplace_back(filter_range, cref(products), start, end,
                             K, U, ref(parts[i]));
    }
    for (thread& t : threads) {
        t.join();
    }
    vector<size_t> result;
    size_t count = 0;
    for (const vector<size_t>& part : parts) {
        count += part.size();
    }
    result.reserve(count);
    for (const vector<size_t>& part : parts) {
        result.insert(result.end(), part.begin(), part.end());
    }
    return result;
}

void print_products(ostream& out, const vector<Product>& products,
                    const vector<size_t>& result) {
    out << fixed << setprecision(2);
    out << "ID\tWeight(g)\tkcal/100g\tProteins(g)\tFats(g)\tCarbs(g)\tTotal kcal\n";
    for (size_t i : result) {
        const Product& p = products[i];
        out << i + 1 << '\t' << p.weight << '\t' << p.calories << '\t'
            << p.proteins << '\t' << p.fats << '\t' << p.carbohydrates << '\t'
            << total_calories(p) << '\n';
    }
}
