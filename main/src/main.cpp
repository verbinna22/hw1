
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <ostream>
#include <random>
#include <utility>
#include <vector>

constexpr uint64_t BYTES_IN_KILOBYTE = 1024;
constexpr uint64_t PROBABLE_PAGE_SIZE = 4 * BYTES_IN_KILOBYTE;

char *align_memory(char *array) {
    return reinterpret_cast<char *>(
        (reinterpret_cast<uint64_t>(array) + PROBABLE_PAGE_SIZE) &
        (~(PROBABLE_PAGE_SIZE - 1)));
}

class RandomGenerator {
private:
    uint64_t size;
    static constexpr uint64_t a = 6364136223846793005ULL;
    static constexpr uint64_t c = 1442695040888963407ULL;

public:
    uint64_t seed = 1;

    explicit RandomGenerator(uint64_t size): size(size) {}

    uint64_t next() {
        seed = (a * seed + c);
        return seed % size;
    }
};

std::pair<double, double> estimate_mean_var(char *array) {
    RandomGenerator generator(1);
    constexpr uint64_t attempts = 256 * 1024;
    constexpr uint64_t attempts_local = 256;
    uint64_t sum = 0;
    uint64_t sum_of_squares = 0;
    array[0] = 0; // warm up
    for (int i = 0; i < attempts; ++i) {
        auto before_write = std::chrono::steady_clock::now();
        for (int j = 0; j < attempts_local; ++j) {
            generator.seed += array[generator.next()];
        }
        auto after_write = std::chrono::steady_clock::now();
        auto duration = (after_write - before_write).count();
        sum += duration;
        sum_of_squares += duration * duration;
    }
    double mean = static_cast<double>(sum) / attempts;
    double variance =
        std::sqrt(static_cast<double>(sum_of_squares) / attempts - mean * mean);
    mean /= attempts_local;
    variance /= attempts_local;
    std::cout << "mean: " << mean << " variance: " << variance << std::endl;
    return std::make_pair(mean, variance);
}

std::pair<double, double> estimate_mean_var_robust(char *array) {
    double mean = 0;
    double var = 0;
    uint64_t attempts = 128;
    for (int i = 0; i < attempts; ++i) {
        auto one_mean_var = estimate_mean_var(array);
        mean += one_mean_var.first;
        var += one_mean_var.second;
    }
    mean /= attempts;
    var /= attempts;
    std::cout << "Mean: " << mean << " Variance: " << var << std::endl;
    return std::make_pair(mean, var);
}

int main(int argc, const char **argv) {
    constexpr uint64_t array_size = 4 * 1024 * 1024;
    char *array = new char[array_size];  // ~1024 pages
    char *aligned_array = align_memory(array);
    constexpr uint64_t aligned_array_size = array_size - PROBABLE_PAGE_SIZE;
    std::cout << static_cast<void *>(array) << " " << static_cast<void *>(aligned_array) << std::endl;

    uint64_t string_size = 64;

    uint64_t all_string_count = aligned_array_size / string_size;

    RandomGenerator generator(all_string_count);
    std::memset(aligned_array, 0, aligned_array_size);
    auto mv = estimate_mean_var_robust(aligned_array);

    for (uint64_t cache_size = 1024; cache_size <= 256 * 1024; //256 1024 * 1024
         cache_size += 512) {
        std::random_device dev;
        uint64_t sum_tick = 0;
        uint64_t string_count = cache_size / string_size;
        uint64_t count_to_estimate_and_mean = 1024;
        uint64_t minimum_to_estimate = 1024;
        uint64_t cycles_to_estimate = std::max<uint64_t>(1, minimum_to_estimate / string_count);

        for (int l = 0; l < count_to_estimate_and_mean; ++l) {
            uint64_t seed = dev();
            generator.seed = seed;
            for (int i = 0; i < string_count; ++i) { // warm up
                generator.seed += aligned_array[generator.next() * string_size];
            }
            auto before_write = std::chrono::steady_clock::now();
            for (int cycle = 0; cycle < cycles_to_estimate; ++cycle) {
                generator.seed = seed;
                for (int i = 0; i < string_count; ++i) {
                    generator.seed += aligned_array[generator.next() * string_size];
                }
            }
            auto after_write = std::chrono::steady_clock::now();
            auto duration = (after_write - before_write).count();
            sum_tick += duration;
        }

        uint64_t all = cycles_to_estimate * string_count * count_to_estimate_and_mean;
        double mean = double(sum_tick) / count_to_estimate_and_mean / (cycles_to_estimate * string_count);
        if (mean > (mv.first + 2 * mv.second)) {
            std::cout << "-----------------------------------------------------" << std::endl;
        }
        std::cout << double(cache_size) / 1024 << "KB size | cash miss % "
                      << 0 << " | mean time:" << mean << " | all (to control overflow):" << all << std::endl;
    }
    delete[] array;
    return 0;
}
