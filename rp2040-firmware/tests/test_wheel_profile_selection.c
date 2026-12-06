#include "device_profile.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    device_profile_init();
    assert(device_profile_get() == DEVICE_PROFILE_UNKNOWN);
    assert(device_profile_set(DEVICE_PROFILE_SIDEWINDER_WHEEL));
    assert(device_profile_get() == DEVICE_PROFILE_SIDEWINDER_WHEEL);
    puts("delayed profile selection: PASS");
    return 0;
}
