#include <iostream>
#include <vector>
#include <future>
#include <numeric>

using namespace std;

int sum (const vector<int>& v1, const vector<int>& v2) {
    future<int> x = async([&v2]{ return accumulate(v1.begin(), v1.end(), 0);});
    return x.get();
}

int main() {
    vector<int> v1 = {1,2};
    vector<int> v2 = {1, 2};
    cout << sum(v1, v2) << endl;
    return 0;
}