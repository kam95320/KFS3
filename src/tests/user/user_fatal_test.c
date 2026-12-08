#include "memory/paging/paging.h"
#include "memory/pmm/pmm.h"
#include "memory/user/user_memory.h"
#include "tests/common/kernel_test_output.h"

void user_test_run(void)
{
    uint32_t *table = paging_user_table();

#if USER_FATAL_TEST == 1
    uint32_t phys = frame_alloc();

    TEST_REQUIRE(phys != 0u);
    TEST_START("UNOWNED");
    table[0] = phys | PAGE_PRESENT | PAGE_USER;
    user_page_alloc(USER_START, PAGE_USER);
#else
    TEST_REQUIRE(user_page_alloc(USER_START, PAGE_USER) == 0);
#if USER_FATAL_TEST == 2
    TEST_START("MISSING");
    table[0] = 0u;
#elif USER_FATAL_TEST == 3
    TEST_START("PERMISSIONS");
    table[0] |= PAGE_WRITABLE;
#elif USER_FATAL_TEST == 4
    uint32_t phys = frame_alloc();

    TEST_REQUIRE(phys != 0u);
    TEST_START("WRONG FRAME");
    table[0] = phys | PAGE_PRESENT | PAGE_USER;
#elif USER_FATAL_TEST == 5
    TEST_START("CORRUPT ALIAS");
    paging_vmm_table()[0] = (table[0] & ~(PAGE_SIZE - 1u)) | PAGE_PRESENT;
#endif
    user_page_free(USER_START);
#endif
    TEST_REQUIRE(0 && "UMM fatal handler must stop the guest");
}
