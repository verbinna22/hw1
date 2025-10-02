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

// нужен для доступа к памяти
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

// посчитать квантиль по числам из std::map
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

    // < 4 KB - регистровый буфер?
    // обычно, L1 кеш в этом диапазоне
    uint64_t initial_value = 4 * 1024;
    uint64_t end_value = 160 * 1024;
    uint64_t stride = 256;
    // сглаживаем полученные значения
    std::unordered_map<uint64_t, double> cache_size_to_time;
    uint64_t linear_size = 64;
    double linear_mean = 0;
    
    for (uint64_t cache_size = initial_value;
         cache_size <= end_value;
         cache_size += stride) {
        std::random_device dev;
        uint64_t sum_tick = 0;
        uint64_t string_count = cache_size / string_size;
        // усредняем для более предсказуемых результатов
        uint64_t count_to_estimate_and_mean = 32 * 1024;
        // погрешность измерения для малого размера кеша создавала очень много шума
        // поэтому для них пришлось замерять несколько раз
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
    }
    // считаем квантили: если мы посмотрим на график, то увидим там ступеньку
    // квантили наиболее вероятно опишут верхнюю и нижнюю
    double quantile_low = calculate_quantile(0.2, cache_size_to_time);
    double quantile_high = calculate_quantile(0.8, cache_size_to_time);
    uint64_t cache_size_middle = 0;
    // здесь мы ищем середину между ступеньками
    for (uint64_t cache_size = initial_value;
         cache_size <= end_value;
         cache_size += stride) {
        auto value = cache_size_to_time.find(cache_size)->second;
        if (std::abs(value - quantile_low) < std::abs(value - quantile_high)) {
            cache_size_middle = cache_size;
        }
    }
    auto cache_size_to_time_lower = cache_size_to_time;
    for (uint64_t cache_size = cache_size_middle;
         cache_size <= end_value;
         cache_size += stride) {
        cache_size_to_time_lower.erase(cache_size);
    }
    uint64_t cache_grow_start_size = 0;
    bool many_steps = false;
    uint64_t start_slowing = 0;
    for (uint64_t cache_size = cache_size_middle - stride;
         cache_size >= initial_value;
         cache_size -= stride) {
        double line_low = calculate_quantile(0.85, cache_size_to_time_lower);
        double line_mid = calculate_quantile(0.9, cache_size_to_time_lower);
        double line_hi = calculate_quantile(0.95, cache_size_to_time_lower);
        // здесь мы проверяем (с помощью квантилей), что зашли на пологий склон
        if (std::abs(line_hi - line_mid) <= std::abs(line_mid - line_low)) {
            // count middle
            double line_low_left =
                calculate_quantile(0.2, cache_size_to_time_lower);
            double line_mid_left =
                calculate_quantile(0.3, cache_size_to_time_lower);
            double line_hi_left =
                calculate_quantile(0.8, cache_size_to_time_lower);
            // здесь мы проверяем (с помощью квантилей), что слева нет ступенек (т е там примерно прямая линия, иначе - спускаемся дальше)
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
    // здесь мы находим ширину перехода между ступеньками
    // с помощью неё будем искать ассоциативность кеша
    // если мы заполнили кеш по максимуму +1 way - у нас будут максимальные проблемы со временем доступа к кешу -
    // максимальное количество промахов
    uint64_t way_size = (start_slowing == 0)
                            ? ((cache_size_middle - cache_grow_start_size) * 2)
                            : (start_slowing - cache_grow_start_size);

    // обычные размеры кеша - такие, округляем наше значение к ближайшему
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
    // вычисляем ассоциативность
    uint64_t associativity = cache_grow_start_size / way_size;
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

    // calculate_cache_size(aligned_array, 64,
    //     aligned_array_size);

    // пытаемся предположить размер кеш-линии (16 - 128 байт - типичные значения)
    // - если реальный размер меньше предполагаемого, то мы с одной стороны, ходим
    // только по некоторым индексам (например, кратным 4, т е используем 1/4 кеша),
    // с другой стороны - мы считаем размер кеш-линии во столько же раз больше,
    // т е в этом случае мы получим корректное значение
    // - если же размер линии больше - то мы грузим лишние линии в кеш (считаем что линия 32 Б, в то время как она 64 Б)
    // т. о. наш оценочный размер кеша окажется меньше, чем посчитанный на предыдущих фазах
    for (uint64_t string_size = 128; string_size >= 16; string_size /= 2) {
        auto result = calculate_cache_size(aligned_array, string_size,
        aligned_array_size);
        if (result.first < previous_result) {
            break;
        }
        cache_line_size = string_size;
        associativity = result.second;
        previous_result = result.first;
    }
    std::cout << "Cache line size: " << cache_line_size << "B Cache size: " <<
    previous_result << "B Associativity: " << associativity << std::endl;

    delete[] array;
    return 0;
}
