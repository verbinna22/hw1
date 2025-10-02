
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <ostream>
#include <random>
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

std::pair<double, double> estimate_mean_var(uint64_t *array,
                                            uint64_t array_size) {
    constexpr uint64_t attempts = 1000;
    constexpr uint64_t attempts_local = 1000;
    std::random_device device;
    std::mt19937 rng(device());
    std::uniform_int_distribution<std::mt19937::result_type> distribution(
        0, array_size);
    for (int i = array_size; i > 0; --i) {
        array[i - 1] = distribution(rng);
    }
    array[0] = distribution(rng) % predicted_cache_line_size;  // warm up
    uint64_t sum = 0;
    uint64_t sum_of_squares = 0;
    // measure time of memory use
    uint64_t index = 0;
    for (int i = 0; i < attempts; ++i) {
        auto before_write = std::chrono::steady_clock::now();
        for (int j = 0; j < attempts_local; ++j) {
            index = array[index];
        }
        auto after_write = std::chrono::steady_clock::now();
        array[0] += index;
        auto duration = (after_write - before_write).count();
        sum += duration;
        sum_of_squares += duration * duration;
        // std::cout << duration << " " << sum_of_squares << std::endl;
    }
    double mean = static_cast<double>(sum) / attempts;
    double variance =
        std::sqrt(static_cast<double>(sum_of_squares) / attempts - mean * mean);
    mean /= attempts_local;
    variance /= attempts_local;
    std::cout << "mean: " << mean << " variance: " << variance << " " << static_cast<double>(sum_of_squares) / attempts / attempts_local << std::endl;
    return std::make_pair(mean, variance);
}

int main(int argc, const char **argv) {
    uint64_t array_size_u = 2 * 1024 * 1024 / sizeof(uint64_t);
    uint64_t *array = new uint64_t[array_size_u];  // ~64 pages
    uint64_t *aligned_array = align_memory(array);
    uint64_t aligned_array_size_u = array_size_u - 1024;
    std::cout << array << " " << aligned_array << std::endl;
    uint64_t string_size_u = 32 / sizeof(uint64_t);
    // uint64_t min_array_size_u = 512 / sizeof(uint64_t);
    // uint64_t max_array_size_u = 1024 * 1024 / sizeof(uint64_t);
    std::random_device device;
    std::mt19937 rng(device());

    
    auto mv = estimate_mean_var(aligned_array, aligned_array_size_u);

    uint64_t sum = 0;
    for (uint64_t cache_size = 4 * 1024; cache_size <= 256 * 1024; //256 1024 * 1024
         cache_size += 512) { // *=2
        // bool all_was_good = true;
        // bool all_was_bad = true;
        uint64_t all = 0;
        uint64_t bad = 0;
        uint64_t sum_tick = 0;
        uint64_t cache_size_u = cache_size / sizeof(uint64_t);
        uint64_t undetermined_size_u =
                cache_size_u / string_size_u;
        uint64_t mean_value = 500;

        for (int l = 0; l < mean_value; ++l) {
            { // calculate sequence
                std::vector<uint64_t> wasnt_index;
                for (uint64_t i = string_size_u; i < aligned_array_size_u;
                    i += string_size_u) {
                    wasnt_index.push_back(i);
                }
                uint64_t previous_index = 0;
                std::vector<uint64_t> sequence;
                for (uint64_t i = 0; i < aligned_array_size_u - string_size_u; i += string_size_u) {
                    std::uniform_int_distribution<std::mt19937::result_type>
                        distribution(0, wasnt_index.size() - 1);
                    uint64_t index_of_index = distribution(rng);
                    uint64_t index = wasnt_index[index_of_index];
                    {
                        aligned_array[previous_index] = index;
                        previous_index = index;
                    }
                    if (sequence.size() <= undetermined_size_u) {
                        sequence.push_back(previous_index);
                    }
                    std::swap(wasnt_index.back(), wasnt_index[index_of_index]);
                    wasnt_index.pop_back();
                }
                previous_index = 0;
                for (uint64_t i = 0; i < cache_size_u; i += string_size_u) {
                    std::uniform_int_distribution<std::mt19937::result_type>
                        distribution(0, sequence.size() - 1);
                    uint64_t index_of_index = distribution(rng);
                    uint64_t index = sequence[index_of_index];
                    {
                        aligned_array[previous_index + 1] = index;
                        previous_index = index;
                    }
                    std::swap(sequence.back(), sequence[index_of_index]);
                    sequence.pop_back();
                }
            }

            for (int k = 0; k < 10; ++k) { // warm up
                uint64_t index = 0;
                for (uint64_t i = 0; i < undetermined_size_u; ++i) {
                    index = aligned_array[index];
                }
                sum += index;
            }
            
            uint64_t index = 0;
            auto before_write = std::chrono::steady_clock::now();
            for (uint64_t i = 0; i < undetermined_size_u; ++i) {
                index = aligned_array[index + 1];
                // bool is_bad = duration > (mv.first + 3 * mv.second); // 50 was good
                // all++;
                // bad += is_bad;
                // all_was_bad = all_was_bad && is_bad;
                // all_was_good = all_was_good && (!is_bad);
                // if (is_bad) {
                    // std::cout << duration << "ns " << cache_size <<
                    // std::endl;
                // }
                // sum += value;
                // index = value;
            }
            auto after_write = std::chrono::steady_clock::now();
            auto duration = (after_write - before_write).count();
            sum += index;
            sum_tick += duration;
        }
        all = undetermined_size_u * mean_value;
        // calculations
        double mean = double(sum_tick) / all;
        if (mean > (mv.first + 2 * mv.second)) {
            std::cout << "-----------------------------------------------------" << std::endl;
        }
        std::cout << cache_size / 1024 << "KB size | cash miss % "
                      << double(bad) * 100 / all << " | mean time:" << mean << " | all (to control overflow):" << all << std::endl;
    }
    std::cout << sum << std::endl;
    delete[] array;
    return 0;
}
