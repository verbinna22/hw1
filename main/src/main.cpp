
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <ostream>
#include <random>
#include <unordered_map>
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

    explicit RandomGenerator(uint64_t size) : size(size) {}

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
    array[0] = 0;  // warm up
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

double calculate_quantile(
    double quantile, std::unordered_map<uint64_t, double> &cache_size_to_time) {
    std::vector<double> values;
    values.reserve(cache_size_to_time.size());
    for (auto pair : cache_size_to_time) {
        values.push_back(pair.second);
    }
    std::sort(values.begin(), values.end());
    uint64_t index = uint64_t(values.size() * quantile);
    return values[index];
}

std::pair<uint64_t, uint64_t> calculate_cache_size(
    char *aligned_array, uint64_t string_size, uint64_t aligned_array_size) {
    uint64_t all_string_count = aligned_array_size / string_size;

    RandomGenerator generator(all_string_count);
    std::memset(aligned_array, 0, aligned_array_size);
    // auto mv = estimate_mean_var_robust(aligned_array);

    uint64_t initial_value = 4 * 1024;
    uint64_t end_value = 160 * 1024;
    uint64_t stride = 256;
    std::unordered_map<uint64_t, double> cache_size_to_time;
    uint64_t linear_size = 64;
    double linear_mean = 0;
    // < 4 KB - регистровый буфер
    for (uint64_t cache_size = initial_value;
         cache_size <= end_value;  // 256 * 1024
         cache_size += stride) {
        std::random_device dev;
        uint64_t sum_tick = 0;
        uint64_t string_count = cache_size / string_size;
        uint64_t count_to_estimate_and_mean = 2 * 1024;  // 32 * 1024;
        uint64_t minimum_to_estimate = 1024;
        uint64_t cycles_to_estimate =
            std::max<uint64_t>(1, minimum_to_estimate / string_count);

        for (int l = 0; l < count_to_estimate_and_mean; ++l) {
            uint64_t seed = dev();
            generator.seed = seed;
            for (int i = 0; i < string_count; ++i) {  // warm up
                generator.seed += aligned_array[generator.next() * string_size];
            }
            auto before_write = std::chrono::steady_clock::now();
            for (int cycle = 0; cycle < cycles_to_estimate; ++cycle) {
                generator.seed = seed;
                for (int i = 0; i < string_count; ++i) {
                    generator.seed +=
                        aligned_array[generator.next() * string_size];
                }
            }
            auto after_write = std::chrono::steady_clock::now();
            auto duration = (after_write - before_write).count();
            sum_tick += duration;
        }

        uint64_t all =
            cycles_to_estimate * string_count * count_to_estimate_and_mean;
        double mean = double(sum_tick) / count_to_estimate_and_mean /
                      (cycles_to_estimate * string_count);

        linear_mean += mean;
        if (cache_size_to_time.size() >= linear_size) {
            linear_mean -=
                cache_size_to_time.find(cache_size - stride * linear_size)
                    ->second;
        }
        uint64_t current_divider =
            std::min(cache_size_to_time.size() + 1, linear_size);
        cache_size_to_time[cache_size] = linear_mean / current_divider;

        std::cout << double(cache_size) / 1024 << "KB size | cash miss % " << 0
                  << " | mean time:" << mean
                  << " | all (to control overflow):" << all << std::endl;
    }
    // std::cout << "-----------------------------------------------------" <<
    // std::endl;
    for (uint64_t cache_size = initial_value;
         cache_size <= end_value;  // 256 * 1024
         cache_size += stride) {
        std::cout << double(cache_size) / 1024 << "KB size | cash miss % " << 0
                  << " | mean time:"
                  << cache_size_to_time.find(cache_size)->second
                  << " | all (to control overflow):" << 0 << std::endl;
    }
    double quantile_low = calculate_quantile(0.2, cache_size_to_time);
    double quantile_high = calculate_quantile(0.8, cache_size_to_time);
    uint64_t cache_size_middle = 0;
    for (uint64_t cache_size = initial_value;
         cache_size <= end_value;  // 256 * 1024
         cache_size += stride) {
        auto value = cache_size_to_time.find(cache_size)->second;
        if (std::abs(value - quantile_low) < std::abs(value - quantile_high)) {
            cache_size_middle = cache_size;
        }
    }

    std::cout << "q80 " << quantile_high << " q20 " << quantile_low
              << std::endl;
    std::cout << "middle cs " << double(cache_size_middle) / 1024 << std::endl;
    auto cache_size_to_time_lower = cache_size_to_time;
    for (uint64_t cache_size = cache_size_middle;
         cache_size <= end_value;  // 256 * 1024
         cache_size += stride) {
        cache_size_to_time_lower.erase(cache_size);
    }
    uint64_t cache_grow_start_size = 0;
    bool many_steps = false;
    uint64_t start_slowing = 0;
    for (uint64_t cache_size = cache_size_middle - stride;
         cache_size >= initial_value;  // 256 * 1024
         cache_size -= stride) {
        double line_low = calculate_quantile(0.85, cache_size_to_time_lower);
        double line_mid = calculate_quantile(0.9, cache_size_to_time_lower);
        double line_hi = calculate_quantile(0.95, cache_size_to_time_lower);
        if (std::abs(line_hi - line_mid) <= std::abs(line_mid - line_low)) {
            // count middle
            double line_low_left =
                calculate_quantile(0.2, cache_size_to_time_lower);
            double line_mid_left =
                calculate_quantile(0.3, cache_size_to_time_lower);
            double line_hi_left =
                calculate_quantile(0.8, cache_size_to_time_lower);
            std::cout << "cst " << double(cache_size) / 1024 << std::endl;
            if ((line_hi_left - line_low_left) /
                    (line_mid_left - line_low_left) <=
                6.4) {
                cache_grow_start_size = cache_size;
                break;
            } else {
                many_steps = true;
            }
        } else if (many_steps) {
            start_slowing = cache_size;
            many_steps = false;
        }
        cache_size_to_time_lower.erase(cache_size);
    }
    uint64_t way_size = (start_slowing == 0)
                            ? ((cache_size_middle - cache_grow_start_size) * 2)
                            : (start_slowing - cache_grow_start_size);

    std::cout << "cs " << double(cache_grow_start_size) / 1024 << std::endl;
    if (cache_grow_start_size >= 16 * 1024) {
        cache_grow_start_size += 8 * 1024;
        cache_grow_start_size /= 16 * 1024;
        cache_grow_start_size *= 16 * 1024;
    } else if (cache_grow_start_size >= 8 * 1024) {
        cache_grow_start_size += 4 * 1024;
        cache_grow_start_size /= 8 * 1024;
        cache_grow_start_size *= 8 * 1024;
    } else {
        cache_grow_start_size += 2 * 1024;
        cache_grow_start_size /= 4 * 1024;
        cache_grow_start_size *= 4 * 1024;
    }
    uint64_t associativity = cache_grow_start_size / way_size;
    std::cout << associativity << "-ass cs " << double(cache_grow_start_size) / 1024 << std::endl;
    return std::make_pair(cache_grow_start_size, associativity);
}

int main(int argc, const char **argv) {
    constexpr uint64_t array_size = 4 * 1024 * 1024;
    char *array = new char[array_size];  // ~1024 pages
    char *aligned_array = align_memory(array);
    constexpr uint64_t aligned_array_size = array_size - PROBABLE_PAGE_SIZE;
    std::cout << static_cast<void *>(array) << " "
              << static_cast<void *>(aligned_array) << std::endl;

    uint64_t cache_line_size = 0;
    uint64_t previous_result = 0;
    uint64_t associativity = 0;

    calculate_cache_size(aligned_array, 64,
        aligned_array_size);

    // for (uint64_t string_size = 128; string_size >= 32; string_size /= 2) {
    //     auto result = calculate_cache_size(aligned_array, string_size,
    //     aligned_array_size);
    //     cache_line_size = string_size;
    //     associativity = result.second;
    //     if (result.first < previous_result) {
    //         break;
    //     }
    //     previous_result = result.first;
    // }
    // std::cout << "Cache line size: " << cache_line_size << " Cache size: " <<
    // previous_result << " Associativity: " << associativity << std::endl;

    delete[] array;
    return 0;
}
