
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <ostream>
#include <random>
#include <unordered_set>
#include <utility>
#include <vector>

constexpr uint64_t BYTES_IN_KILOBYTE = 1024;
constexpr uint64_t PROBABLE_PAGE_SIZE = 4 * BYTES_IN_KILOBYTE;

uint64_t *align_memory(uint64_t *array) {
    return reinterpret_cast<uint64_t *>(
        (reinterpret_cast<uint64_t>(array) + PROBABLE_PAGE_SIZE) &
        (~(PROBABLE_PAGE_SIZE - 1)));
}

uint64_t predicted_cache_line_size = 1;

uint64_t estimate_cache_line_size(uint64_t *array, uint64_t array_size) {
    constexpr uint64_t attempts = 1000;
    std::random_device device;
    std::mt19937 rng(device());
    std::uniform_int_distribution<std::mt19937::result_type> distribution(
        0, array_size);
    for (int i = array_size; i > 0; --i) {
        array[i - 1] = distribution(rng);
    }
    array[0] = distribution(rng);  // warm up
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
        auto duration = (after_write - before_write).count();
        sum += duration;
        sum_of_squares += duration * duration;
        // std::cout << duration << std::endl;
    }
    double mean = static_cast<double>(sum) / attempts;
    double variance =
        std::sqrt(static_cast<double>(sum_of_squares) / attempts - mean * mean);
    std::cout << "mean: " << mean << " variance: " << variance << std::endl;
    for (;;) {
        predicted_cache_line_size *= 2;
        std::cout << predicted_cache_line_size << std::endl;
        while (index < predicted_cache_line_size / 2) {
            uint64_t read_value = array[index];
            uint64_t write_value = distribution(rng);
            index = read_value % predicted_cache_line_size;
            auto before_write = std::chrono::steady_clock::now();
            array[index] = write_value;
            auto after_write = std::chrono::steady_clock::now();
            auto duration = (after_write - before_write).count();
            std::cout << duration << " " << index << std::endl;
            if (static_cast<double>(duration) > (mean + 100 * variance)) {
                goto end;
                std::cout << (predicted_cache_line_size / 2) << std::endl;
            }
        }
        if (predicted_cache_line_size > array_size / 2) {
            break;
        }
    }
end:
    std::cout << (predicted_cache_line_size / 2) << std::endl;
    return 0;
}

std::pair<double, double> estimate_mean_var(uint64_t *array,
                                            uint64_t array_size) {
    constexpr uint64_t attempts = 1000;
    std::random_device device;
    std::mt19937 rng(device());
    std::uniform_int_distribution<std::mt19937::result_type> distribution(
        0, array_size);
    for (int i = array_size; i > 0; --i) {
        array[i - 1] = distribution(rng);
    }
    array[0] = distribution(rng);  // warm up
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
        auto duration = (after_write - before_write).count();
        sum += duration;
        sum_of_squares += duration * duration;
        // std::cout << duration << std::endl;
    }
    double mean = static_cast<double>(sum) / attempts;
    double variance =
        std::sqrt(static_cast<double>(sum_of_squares) / attempts - mean * mean);
    std::cout << "mean: " << mean << " variance: " << variance << std::endl;
    return std::make_pair(mean, variance);
}

int main(int argc, const char **argv) {
    uint64_t array_size_u = 2 * 1024 * 1024 / sizeof(uint64_t);
    uint64_t *array = new uint64_t[array_size_u];  // ~64 pages
    uint64_t *aligned_array = align_memory(array);
    uint64_t aligned_array_size_u = array_size_u - 1;
    std::cout << array << " " << aligned_array << std::endl;
    uint64_t string_size_u = 128 / sizeof(uint64_t);
    uint64_t min_array_size_u = 512 / sizeof(uint64_t);
    uint64_t max_array_size_u = 1024 * 1024 / sizeof(uint64_t);
    std::random_device device;
    std::mt19937 rng(device());

    
    auto mv = estimate_mean_var(aligned_array, aligned_array_size_u);

    uint64_t sum = 0;
    for (uint64_t cache_size = 512; cache_size <= 1024 * 1024;
         cache_size *= 2) {

        for (uint64_t j = 0; j < /*string_size_u*/1; ++j) {
            std::vector<uint64_t> wasnt_index;
            for (uint64_t i = string_size_u; i < aligned_array_size_u;
                i += string_size_u) {
                wasnt_index.push_back(i);
            }
            for (uint64_t i = 0; i < aligned_array_size_u - string_size_u; i += string_size_u) {
                std::uniform_int_distribution<std::mt19937::result_type>
                    distribution(0, wasnt_index.size() - 1);
                uint64_t index_of_index = distribution(rng);
                uint64_t index = wasnt_index[index_of_index];
                {
                    aligned_array[i + j] = index;
                }
                std::swap(wasnt_index.back(), wasnt_index[index_of_index]);
                wasnt_index.pop_back();
            }
        }
        
        uint64_t undetermined_size_u =
            cache_size / sizeof(uint64_t) / string_size_u;
        for (uint64_t j = 0; j < /*string_size_u*/1; ++j) {
            uint64_t index = 0;
            for (uint64_t i = 0; i < undetermined_size_u; ++i) {
                uint64_t value = aligned_array[index + j];
                sum += value;
                index = value;
            }
        }
        // for (uint64_t j = 0; j < cache_size / sizeof(uint64_t); ++j) {
        //     uint64_t value = aligned_array[j];
        //     sum += value;
        // }
        bool all_was_good = true;
        bool all_was_bad = true;
        uint64_t all = 0;
        uint64_t bad = 0;
        // for (uint64_t j = 0; j < string_size_u; ++j) {
            uint64_t j = 0;
            uint64_t index = 0;
            for (uint64_t i = 0; i < undetermined_size_u; ++i) {
                auto before_write = std::chrono::steady_clock::now();
                uint64_t value = aligned_array[index + j];
                auto after_write = std::chrono::steady_clock::now();
                auto duration = (after_write - before_write).count();
                bool is_bad = duration > mv.first + 50 * mv.second;
                all++;
                bad += is_bad;
                all_was_bad = all_was_bad && is_bad;
                all_was_good = all_was_good && (!is_bad);
                // if (is_bad) {
                //     std::cout << duration << "ns " << cache_size <<
                //     std::endl;
                // }
                sum += value;
                index = value;
            }
        // }
        if (!all_was_good) {
            std::cout << cache_size / 1024 << " not all was good "
                      << double(bad) * 100 / all << std::endl;
        }
        if (all_was_bad) {
            std::cout << cache_size / 1024 << " all was bad" << std::endl;
        }
    }
    std::cout << sum << std::endl;
    delete[] array;
    return 0;
}
