#pragma once

#include <vector>
#include <cstddef>
#include <iosfwd>

using namespace std;

struct Product {
    double weight;
    double calories;
    double proteins;
    double fats;
    double carbohydrates;
};

vector<Product> generate_products(int size);
double total_calories(const Product& product);
void filter_range(const vector<Product>& products, size_t start, size_t end,
                  double K, double U, vector<size_t>& result);
vector<size_t> filter_single(const vector<Product>& products, double K, double U);
vector<size_t> filter_parallel(const vector<Product>& products, int threadCount,
                               double K, double U);
void print_products(ostream& out, const vector<Product>& products,
                    const vector<size_t>& result);
