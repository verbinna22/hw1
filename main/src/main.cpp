
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <ostream>
#include <random>

constexpr uint64_t BYTES_IN_KILOBYTE = 1024;
constexpr uint64_t PROBABLE_PAGE_SIZE = 4 * BYTES_IN_KILOBYTE;

uint64_t *align_memory(uint64_t *array) {
    return reinterpret_cast<uint64_t *>(
        reinterpret_cast<uint64_t>(array + PROBABLE_PAGE_SIZE) &
        (~(PROBABLE_PAGE_SIZE - 1)));
}

uint64_t predicted_cache_line_size = 1;

uint64_t estimate_cache_line_size(uint64_t *array) {
    constexpr uint64_t attempts = 1000;
    std::random_device device;
    std::mt19937 rng(device());
    std::uniform_int_distribution<std::mt19937::result_type> distribution(0,PROBABLE_PAGE_SIZE);
    array[0] = distribution(rng); // warm up
    uint64_t sum = 0;
    uint64_t sum_of_squares = 0;
    // measure time of memory use
    uint64_t index = 0;
    for (int i = 0; i < attempts; ++i) {
        uint64_t read_value = array[index];
        uint64_t write_value = distribution(rng);
        auto before_write = std::chrono::steady_clock::now();
        array[index] = write_value;
        auto after_write = std::chrono::steady_clock::now();
        index = read_value % predicted_cache_line_size;
        auto duration =  (after_write - before_write).count();
        sum += duration;
        sum_of_squares += duration * duration;
        //std::cout << duration << std::endl;
    }
    double mean = static_cast<double>(sum) / attempts;
    double variance = std::sqrt(static_cast<double>(sum_of_squares) / attempts - mean * mean);
    std::cout << "mean: " << mean << " variance: " << variance << std::endl;
    for ( ;; ) {
        predicted_cache_line_size *= 2;
        std::cout << predicted_cache_line_size << std::endl;
        while (index < predicted_cache_line_size / 2) {
            uint64_t read_value = array[index];
            uint64_t write_value = distribution(rng);
            index = read_value % predicted_cache_line_size;
            auto before_write = std::chrono::steady_clock::now();
            array[index] = write_value;
            auto after_write = std::chrono::steady_clock::now();
            auto duration =  (after_write - before_write).count();
            std::cout << duration << " " << index << std::endl;
            if (static_cast<double>(duration) > (mean + 100 * variance)) {
                goto end;
            }
        }
    }
end:
    std::cout << (predicted_cache_line_size / 2) << std::endl;
    return 0;
}

int main(int argc, const char **argv) {
    uint64_t *array = new uint64_t[PROBABLE_PAGE_SIZE];  // ~8 pages
    uint64_t *aligned_array = align_memory(array);
    estimate_cache_line_size(aligned_array);
    delete[] array;
    return 0;
}
