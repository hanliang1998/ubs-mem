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
 * Hardware functional test for UBS Memory shared memory.
 * Usage: ./ubsm_shmem_test [--size BYTES] [--flags FLAGS] [--log-level 0..4] [--region NAME]
 * Default: 128 MiB, UBSM_FLAG_CACHE, info log, region "default"
 */

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ubs_mem.h"

namespace {
constexpr size_t DEFAULT_SIZE = 128UL * 1024UL * 1024UL;
constexpr size_t SIZE_ALIGN = 4UL * 1024UL * 1024UL;
constexpr size_t MARK_SIZE = 64;
constexpr char DEFAULT_REGION[] = "default";
constexpr char MESSAGE[] = "ubs-mem shmem test";

struct TestConfig {
    size_t size{DEFAULT_SIZE};
    uint64_t flags{UBSM_FLAG_CACHE};
    int logLevel{1};
    const char *region{DEFAULT_REGION};
};

struct DataMark {
    char message[32];
    uint64_t pid;
    uint64_t size;
    uint64_t offset;
};
static_assert(sizeof(DataMark) <= MARK_SIZE, "DataMark must fit in MARK_SIZE");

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
                 "Usage: %s [--size BYTES] [--flags FLAGS] [--log-level 0..4] [--region NAME]\n"
                 "Shared-memory functional test: allocate, map, write, verify, unmap, deallocate.\n"
                 "Default: size=%zu, flags=0 (UBSM_FLAG_CACHE), log-level=1, region=default.\n"
                 "Size must be a positive multiple of 4 MiB. --flags accepts decimal or 0xHEX.\n"
                 "CACHE mode uses set_ownership; NONCACHE / ONLY_IMPORT_NONCACHE write the mapping directly.\n",
                 program, DEFAULT_SIZE);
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
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            PrintUsage(argv[0]);
            return 1;
        }
    }
    if ((config.flags & UBSM_FLAG_WITH_LOCK) != 0) {
        std::fprintf(stderr, "This test does not cover UBSM_FLAG_WITH_LOCK.\n");
        return 1;
    }
    return 0;
}

bool SkipOwnership(uint64_t flags)
{
    return (flags & (UBSM_FLAG_NONCACHE | UBSM_FLAG_ONLY_IMPORT_NONCACHE)) != 0;
}

int SetOwnership(const char *name, void *address, size_t size, int prot)
{
    const int ret = ubsmem_shmem_set_ownership(name, address, size, prot);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_shmem_set_ownership(prot=%d) failed: %d\n", prot, ret);
    }
    return ret;
}

void FillMark(DataMark &mark, uint64_t offset, size_t size)
{
    std::memset(&mark, 0, sizeof(mark));
    std::snprintf(mark.message, sizeof(mark.message), "%s", MESSAGE);
    mark.pid = static_cast<uint64_t>(getpid());
    mark.size = size;
    mark.offset = offset;
}

const uint64_t *MarkOffsets(size_t size, uint64_t (&offsets)[3])
{
    offsets[0] = 0;
    offsets[1] = size / 2;
    offsets[2] = size - MARK_SIZE;
    return offsets;
}

void WriteMarks(void *address, size_t size)
{
    auto *base = static_cast<unsigned char *>(address);
    uint64_t offsets[3];
    DataMark expected{};
    MarkOffsets(size, offsets);
    for (uint64_t offset : offsets) {
        FillMark(expected, offset, size);
        std::memcpy(base + offset, &expected, sizeof(expected));
    }
}

bool CheckMarks(const void *address, size_t size)
{
    const auto *base = static_cast<const unsigned char *>(address);
    uint64_t offsets[3];
    DataMark expected{};
    DataMark actual{};
    MarkOffsets(size, offsets);
    for (uint64_t offset : offsets) {
        FillMark(expected, offset, size);
        std::memcpy(&actual, base + offset, sizeof(actual));
        if (std::memcmp(&actual, &expected, sizeof(expected)) != 0) {
            std::fprintf(stderr, "Shared-memory data verification failed at offset %llu.\n",
                         static_cast<unsigned long long>(offset));
            return false;
        }
    }
    return true;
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

int RunShareTest(const TestConfig &config)
{
    char shmName[MAX_SHM_NAME_LENGTH + 1] = {};
    int ret = std::snprintf(shmName, sizeof(shmName), "ubsm_shmem_test_%ld", static_cast<long>(getpid()));
    if (ret < 0 || static_cast<size_t>(ret) >= sizeof(shmName)) {
        std::fprintf(stderr, "Failed to construct the shared-memory name.\n");
        return 1;
    }

    bool initialized = false;
    bool allocated = false;
    bool mapped = false;
    void *address = nullptr;
    size_t mappedSize = config.size;
    int result = 1;

    if (Initialize(config, initialized) != UBSM_OK) {
        return result;
    }

    ret = ubsmem_shmem_allocate(config.region, shmName, config.size, S_IRUSR | S_IWUSR, config.flags);
    if (ret != UBSM_OK) {
        std::fprintf(stderr, "ubsmem_shmem_allocate failed: %d\n", ret);
        goto cleanup;
    }
    allocated = true;

    {
        ubsmem_shmem_info_t info{};
        ret = ubsmem_shmem_lookup(shmName, &info);
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_shmem_lookup failed: %d\n", ret);
            goto cleanup;
        }
        mappedSize = info.size;
        std::printf("Allocated %s region=%s size=%zu flags=0x%llx mem_num=%u unit=%llu\n", shmName, config.region,
                    mappedSize, static_cast<unsigned long long>(config.flags), info.mem_num,
                    static_cast<unsigned long long>(info.mem_unit_size));
    }

    {
        const int mapProt = SkipOwnership(config.flags) ? (PROT_READ | PROT_WRITE) : PROT_NONE;
        ret = ubsmem_shmem_map(nullptr, mappedSize, mapProt, MAP_SHARED, shmName, 0, &address);
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_shmem_map failed: %d\n", ret);
            goto cleanup;
        }
        mapped = true;
        std::printf("Mapped %s at %p\n", shmName, address);
    }

    if (!SkipOwnership(config.flags)) {
        if (SetOwnership(shmName, address, mappedSize, PROT_READ | PROT_WRITE) != UBSM_OK) {
            goto cleanup;
        }
    }
    WriteMarks(address, mappedSize);
    if (!CheckMarks(address, mappedSize)) {
        goto cleanup;
    }
    if (!SkipOwnership(config.flags)) {
        // Releasing ownership flushes and invalidates the cache for this mapping.
        if (SetOwnership(shmName, address, mappedSize, PROT_NONE) != UBSM_OK) {
            goto cleanup;
        }
        if (SetOwnership(shmName, address, mappedSize, PROT_READ) != UBSM_OK) {
            goto cleanup;
        }
        if (!CheckMarks(address, mappedSize)) {
            goto cleanup;
        }
        if (SetOwnership(shmName, address, mappedSize, PROT_NONE) != UBSM_OK) {
            goto cleanup;
        }
    }

    std::printf("Shared-memory test passed: %s\n", shmName);
    result = 0;

cleanup:
    if (mapped) {
        ret = ubsmem_shmem_unmap(address, mappedSize);
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_shmem_unmap failed: %d\n", ret);
            result = 1;
        }
    }
    if (allocated) {
        ret = ubsmem_shmem_deallocate(shmName);
        if (ret != UBSM_OK) {
            std::fprintf(stderr, "ubsmem_shmem_deallocate failed: %d\n", ret);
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
    return RunShareTest(config);
}
