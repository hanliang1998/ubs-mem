/*
 * Copyright (c) Huawei Technologies Co., Ltd. 2026. All rights reserved.

 * ubs-mem is licensed under the Mulan PSL v2.
 * You can use this software according to the terms and conditions of the Mulan PSL v2.
 * You may obtain a copy of Mulan PSL v2 at:
 *      http://license.coscl.org.cn/MulanPSL2
 * THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
 * See the Mulan PSL v2 for more details.
 */

/*
 * Hardware functional test for UBS Memory lease (borrow).
 * Usage: ./ubsm_lease_test [--size BYTES] [--flags FLAGS] [--log-level 0..4]
 *                         [--region NAME] [--hold-seconds SECONDS]
 * Default: 128 MiB, flags=0 (FD borrow), info log, region "default", hold 0
 * After mapping, write "Leased-memory：" and fill the rest with '0'. If that
 * zeros sentence is already present, fill the rest with '1' instead.
 * --hold-seconds keeps the mapping after the write so the lender can inspect it.
 */

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ubs_mem.h"

namespace {
constexpr size_t DEFAULT_SIZE = 128UL * 1024UL * 1024UL;
constexpr size_t SIZE_ALIGN = 4UL * 1024UL * 1024UL;
constexpr size_t NUMA_MIN_SIZE = 128UL * 1024UL * 1024UL;
constexpr unsigned MAX_HOLD_SECONDS = 86400;
constexpr char DEFAULT_REGION[] = "default";
// Fullwidth colon matches the requested sentence: "Leased-memory：00000...."
constexpr char SENTENCE_PREFIX[] = "Leased-memory：";
constexpr size_t SENTENCE_PREFIX_LEN = sizeof(SENTENCE_PREFIX) - 1;

struct TestConfig {
    size_t size{DEFAULT_SIZE};
    uint64_t flags{0};
    int logLevel{1};
    unsigned holdSeconds{0};
    const char *region{DEFAULT_REGION};
};

bool ParseUnsigned(const char *text, int base, uint64_t &value)
{
    if (text == nullptr || text[0] < '0' || text[0] > '9') {
        return false;
    }
    char *end = nullptr;
    errno = 0;
    const auto parsed = std::strtoull(text, &end, base);
    if (errno != 0 || end == text || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

void PrintUsage(const char *program)
{
    std::fprintf(stderr,
                 "Usage: %s [--size BYTES] [--flags FLAGS] [--log-level 0..4] [--region NAME] "
                 "[--hold-seconds SECONDS]\n"
                 "Lease/borrow functional test: malloc, write, verify, free.\n"
                 "Default: size=%zu, flags=0 (FD borrow), log-level=1, region=default, hold=0.\n"
                 "Size must be a positive multiple of 4 MiB. --flags accepts decimal or 0xHEX.\n"
                 "UBSM_FLAG_MALLOC_WITH_NUMA (0x40) requires at least 128 MiB.\n"
                 "--hold-seconds keeps the mapping after the write (0..%u) for lender inspection.\n",
                 program, DEFAULT_SIZE, MAX_HOLD_SECONDS);
}

int ParseArgs(int argc, char *argv[], TestConfig &config)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            PrintUsage(argv[0]);
            return 2;
        }
        if (i + 1 >= argc) {
            std::fprintf(stderr, "Missing value for %s.\n", argv[i]);
            PrintUsage(argv[0]);
            return 1;
        }
        if (std::strcmp(argv[i], "--size") == 0) {
            uint64_t value = 0;
            if (!ParseUnsigned(argv[++i], 10, value) || value == 0 || value % SIZE_ALIGN != 0) {
                std::fprintf(stderr, "--size must be a positive multiple of 4 MiB.\n");
                return 1;
            }
            config.size = static_cast<size_t>(value);
        } else if (std::strcmp(argv[i], "--flags") == 0) {
            uint64_t value = 0;
            if (!ParseUnsigned(argv[++i], 0, value)) {
                std::fprintf(stderr, "Invalid --flags.\n");
                return 1;
            }
            config.flags = value;
        } else if (std::strcmp(argv[i], "--log-level") == 0) {
            uint64_t value = 0;
            if (!ParseUnsigned(argv[++i], 10, value) || value > 4) {
                std::fprintf(stderr, "--log-level must be 0..4.\n");
                return 1;
            }
            config.logLevel = static_cast<int>(value);
        } else if (std::strcmp(argv[i], "--region") == 0) {
            config.region = argv[++i];
        } else if (std::strcmp(argv[i], "--hold-seconds") == 0) {
            uint64_t value = 0;
            if (!ParseUnsigned(argv[++i], 10, value) || value > MAX_HOLD_SECONDS) {
                std::fprintf(stderr, "--hold-seconds must be 0..%u.\n", MAX_HOLD_SECONDS);
                return 1;
            }
            config.holdSeconds = static_cast<unsigned>(value);
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            PrintUsage(argv[0]);
            return 1;
        }
    }
    if (config.flags != 0 && config.flags != UBSM_FLAG_MMAP_HUGETLB_PMD &&
        config.flags != UBSM_FLAG_MALLOC_WITH_NUMA) {
        std::fprintf(stderr, "Lease flags must be 0, UBSM_FLAG_MMAP_HUGETLB_PMD, or UBSM_FLAG_MALLOC_WITH_NUMA.\n");
        return 1;
    }
    if (config.flags == UBSM_FLAG_MALLOC_WITH_NUMA && config.size < NUMA_MIN_SIZE) {
        std::fprintf(stderr, "UBSM_FLAG_MALLOC_WITH_NUMA requires size >= 128 MiB.\n");
        return 1;
    }
    return 0;
}

void PrintClusterStats(const char *title)
{
    ubsmem_cluster_info_t info{};
    const int ret = ubsmem_lookup_cluster_statistic(&info);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_lookup_cluster_statistic (%s) failed: %d\n", title, ret);
        return;
    }
    std::printf("Cluster statistics (%s), host_num=%d\n", title, info.host_num);
    for (int i = 0; i < info.host_num; ++i) {
        for (int j = 0; j < info.host[i].numa_num; ++j) {
            std::printf("  host=%s socket=%u numa=%u total=%llu MiB free=%llu MiB borrow=%llu MiB lend=%llu MiB\n",
                        info.host[i].host_name, info.host[i].numa[j].socket_id, info.host[i].numa[j].numa_id,
                        static_cast<unsigned long long>(info.host[i].numa[j].mem_total / (1024ULL * 1024)),
                        static_cast<unsigned long long>(info.host[i].numa[j].mem_free / (1024ULL * 1024)),
                        static_cast<unsigned long long>(info.host[i].numa[j].mem_borrow / (1024ULL * 1024)),
                        static_cast<unsigned long long>(info.host[i].numa[j].mem_lend / (1024ULL * 1024)));
        }
    }
}

bool HasFilledSentence(const unsigned char *base, size_t size, char fill)
{
    if (size <= SENTENCE_PREFIX_LEN) {
        return false;
    }
    if (std::memcmp(base, SENTENCE_PREFIX, SENTENCE_PREFIX_LEN) != 0) {
        return false;
    }
    return std::all_of(base + SENTENCE_PREFIX_LEN, base + size,
                       [fill](unsigned char value) { return value == static_cast<unsigned char>(fill); });
}

void WriteFilledSentence(unsigned char *base, size_t size, char fill)
{
    std::memcpy(base, SENTENCE_PREFIX, SENTENCE_PREFIX_LEN);
    std::memset(base + SENTENCE_PREFIX_LEN, fill, size - SENTENCE_PREFIX_LEN);
}

void PrintSentencePreview(const unsigned char *base, size_t size, char fill)
{
    char preview[64] = {};
    const size_t previewLen = std::min(size, sizeof(preview) - 1);
    std::memcpy(preview, base, previewLen);
    std::printf("Remote sentence fill='%c' size=%zu prefix+head: %s\n", fill, size, preview);
}

bool WriteLeaseSentence(void *address, size_t size)
{
    if (size <= SENTENCE_PREFIX_LEN) {
        std::fprintf(stderr, "Leased size %zu is too small for the sentence prefix.\n", size);
        return false;
    }
    auto *base = static_cast<unsigned char *>(address);
    const char fill = HasFilledSentence(base, size, '0') ? '1' : '0';
    WriteFilledSentence(base, size, fill);
    if (!HasFilledSentence(base, size, fill)) {
        std::fprintf(stderr, "Failed to verify leased-memory sentence filled with '%c'.\n", fill);
        return false;
    }
    PrintSentencePreview(base, size, fill);
    return true;
}

void HoldLease(unsigned seconds)
{
    if (seconds == 0) {
        return;
    }
    std::printf("Holding leased mapping for %u seconds (pid=%ld) for lender-side inspection.\n", seconds,
                static_cast<long>(getpid()));
    std::fflush(stdout);
    unsigned remaining = seconds;
    while (remaining > 0) {
        remaining = static_cast<unsigned>(::sleep(remaining));
    }
}

int Initialize(const TestConfig &config, bool &initialized)
{
    int ret = ubsmem_set_logger_level(config.logLevel);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_set_logger_level failed: %d\n", ret);
        return ret;
    }
    ubsmem_options_t options{};
    ret = ubsmem_init_attributes(&options);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_init_attributes failed: %d\n", ret);
        return ret;
    }
    ret = ubsmem_initialize(&options);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_initialize failed: %d\n", ret);
        return ret;
    }
    initialized = true;
    return UBSM_OK;
}

int RunLeaseTest(const TestConfig &config)
{
    bool initialized = false;
    void *address = nullptr;
    int result = 1;

    if (Initialize(config, initialized) != UBSM_OK) {
        return result;
    }

    PrintClusterStats("before lease");
    int ret = ubsmem_lease_malloc(config.region, config.size, DISTANCE_DIRECT_NODE, config.flags, &address);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_lease_malloc failed: %d\n", ret);
        goto cleanup;
    }
    std::printf("Leased %zu bytes from region=%s flags=0x%llx at %p\n", config.size, config.region,
                static_cast<unsigned long long>(config.flags), address);

    if (!WriteLeaseSentence(address, config.size)) {
        goto cleanup;
    }
    PrintClusterStats("after lease");
    HoldLease(config.holdSeconds);

    ret = ubsmem_lease_free(address);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_lease_free failed: %d\n", ret);
        address = nullptr;
        goto cleanup;
    }
    address = nullptr;
    std::printf("Lease/borrow test passed.\n");
    result = 0;

cleanup:
    if (address != nullptr) {
        ret = ubsmem_lease_free(address);
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_lease_free failed: %d\n", ret);
            result = 1;
        }
    }
    if (initialized) {
        ret = ubsmem_finalize();
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_finalize failed: %d\n", ret);
            result = 1;
        }
    }
    return result;
}
} // namespace

int main(int argc, char *argv[])
{
    TestConfig config;
    const int parseRet = ParseArgs(argc, argv, config);
    if (parseRet != 0) {
        return parseRet == 2 ? 0 : 1;
    }
    return RunLeaseTest(config);
}
