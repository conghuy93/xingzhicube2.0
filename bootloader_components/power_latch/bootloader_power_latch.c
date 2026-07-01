/**
 * bootloader_power_latch.c
 *
 * Vấn đề: Board dùng mạch chốt nguồn — GPIO48 (Power_Control) phải được kéo
 * HIGH để giữ nguồn. Firmware app làm việc này trong PowerManager constructor.
 *
 * Khi nạp code (flash), esptool reset chip vào ROM bootloader → second-stage
 * bootloader chạy → app KHÔNG chạy → GPIO48 thả nổi (mặc định input) →
 * mạch chốt nhả → nguồn mất → USB ngắt → esptool timeout → phải giữ nút nguồn.
 *
 * Fix: Override weak symbol bootloader_before_init() để kéo GPIO48 HIGH
 * ngay đầu second-stage bootloader, trước khi bất kỳ init nào khác chạy.
 * Nguồn được chốt → USB ổn định → nạp code bình thường không cần giữ nút.
 */

#include "soc/gpio_reg.h"

/* Power_Control = GPIO_NUM_48 (config.h)
 * GPIO 32-53 dùng register bank "high" (_REG1 / _W1TS suffix).
 * Bit position trong high register: 48 - 32 = 16. */
#define POWER_LATCH_PIN  48
#define POWER_LATCH_BIT  (1UL << (POWER_LATCH_PIN - 32))

void bootloader_before_init(void)
{
    /* Set GPIO48 as output */
    REG_SET_BIT(GPIO_ENABLE1_REG, POWER_LATCH_BIT);
    /* Set GPIO48 HIGH — latches the power rail */
    REG_WRITE(GPIO_OUT1_W1TS_REG, POWER_LATCH_BIT);
}
