// Designed by D.electronics
// D.Kernel 1.x.x designed for D.eSystem 7


#include <limine.h>
#include "keyboard.h"
//#include "limine.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "video.h"
#include "calculator.h"
#include "main.h"
#include "D_e_System_version.h"
#include <string.h>
#include "fs.h"
#include "xhci.h"
#include "usb_core.h"
#include "paging.h"
#include "introduction.h"
#include "d_e_shell.h"
#include "file_viewer.h"
#include "fat32_fs.h"
#include "bpb.h"
#include "sleep.h"
#include "ui_desktop.h"
#include "main_ui.h"
#include "desktop_ui.h"
#include "thundercalculator.h"
#include "debug_fw.h"


bool hhdm_phys_to_virt(uint64_t physical_address, uint64_t *virtual_address);

struct limine_framebuffer *framebuffer;
struct superblock superblock;
struct inode inodes [128];
uint32_t *fb;
int setup_yes_no;
int ui_mode;
int ui_mode_2;
int feature_level = 0;












// Set the base revision to 6, this is recommended as this is the latest
// base revision described by the Limine boot protocol specification.
// See specification for further info.

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

// The Limine requests can be placed anywhere, but it is important that
// the compiler does not optimise them away, so, usually, they should
// be made volatile or equivalent, _and_ they should be accessed at least
// once or marked as used with the "used" attribute as done here.

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

// Finally, define the start and end markers for the Limine requests.
// These can also be moved anywhere, to any .c file, as seen fit.

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

// Halt and catch fire function.
static void hcf(void) {
    for (;;) {
        asm ("hlt");
    }
}

// The following will be our kernel's entry point.
// If renaming kmain() to something else, make sure to change the
// linker script accordingly.

//__attribute__((used, section(".limine_requests")))
//static volatile struct limine_disk_request disk_request = {
//    .id = LIMINE_DISK_REQUEST,
//    .revision = 0
//};


__attribute__((used, section(".limine_requests")))
volatile struct limine_firmware_type_request firmware_type_request = {
    .id = LIMINE_FIRMWARE_TYPE_REQUEST_ID,
    .revision = 0
};


__attribute__((used, section(".limine_requests")))
static volatile struct limine_module_request module_request = {
    .id = LIMINE_MODULE_REQUEST_ID,
    .revision = 0
};


__attribute__((used, section(".limine_requests")))
static volatile struct limine_memmap_request memmap_request = {
    .id = LIMINE_MEMMAP_REQUEST_ID,
    .revision = 0
};

struct limine_memmap_response *get_memmap_response(void) {
    return memmap_request.response;
}

__attribute__((used, section(".limine_requests")))
static volatile struct limine_hhdm_request hhdm_request = {
    .id = LIMINE_HHDM_REQUEST_ID,
    .revision = 0
};


bool hhdm_phys_to_virt(uint64_t physical_address,
                       uint64_t *virtual_address) {
    if (hhdm_request.response == NULL ||
        virtual_address == NULL) {
        return false;
    }

    uint64_t offset = hhdm_request.response->offset;

    // check for unsigned integer overflow
    if (physical_address > UINT64_MAX - offset) {
        return false;
    }

    *virtual_address = physical_address + offset;

    return true;
}




bool get_hhdm_offset(uint64_t *offset) {
    if (hhdm_request.response == NULL || offset == NULL) {
        return false;
    }

    *offset = hhdm_request.response->offset;
    return true;
}





void ASCII_desktop_home(struct limine_framebuffer *framebuffer);
void shutdown_computer();
void app_calculator_run();
void kernel_loop();
void ASCII_desktop_ui();
void ui_panic();
void boot_mode_unsuported();
void boot_logo();



// Evaluate memory map
static void u64_to_string(uint64_t value, char *buffer) {
    char temp[21];
    int i = 0;
    int j = 0;

    if (value == 0) {
        buffer[0] = '0';
        buffer[1] = '\0';
        return;
    }

    while (value > 0) {
        temp[i++] = '0' + (value % 10);
        value /= 10;
    }

    while (i > 0) {
        buffer[j++] = temp[--i];
    }

    buffer[j] = '\0';
}



// u64_to_hex
static void u64_to_hex(uint64_t value, char *buffer) {
    const char hex[] = "0123456789ABCDEF";

    buffer[0] = '0';
    buffer[1] = 'x';

    for (int i = 0; i < 16; i++) {
        int shift = 60 - (i * 4);
        buffer[i + 2] = hex[(value >> shift) & 0xF];
    }

    buffer[18] = '\0';
}

static const char *memmap_type_name(uint64_t type) {
    switch (type) {
        case LIMINE_MEMMAP_USABLE:
            return "USABLE";

        case LIMINE_MEMMAP_RESERVED:
            return "RESERVED";

        case LIMINE_MEMMAP_ACPI_RECLAIMABLE:
            return "ACPI RECLAIM";

        case LIMINE_MEMMAP_ACPI_NVS:
            return "ACPI NVS";

        case LIMINE_MEMMAP_BAD_MEMORY:
            return "BAD MEMORY";

        case LIMINE_MEMMAP_BOOTLOADER_RECLAIMABLE:
            return "BOOTLOADER";

        case LIMINE_MEMMAP_EXECUTABLE_AND_MODULES:
            return "KERNEL/MODULES";

        case LIMINE_MEMMAP_FRAMEBUFFER:
            return "FRAMEBUFFER";

        case LIMINE_MEMMAP_RESERVED_MAPPED:
            return "RESERVED MAPPED";

        default:
            return "UNKNOWN";
    }
}


// Examine Memory Map
void memory_map_info(void) {
    if (memmap_request.response == NULL) {
        draw_text(framebuffer, 20, 100,
                  "MEMORY MAP ERROR!", 0xFF0000);
        hcf();
    }

    struct limine_memmap_response *map =
        memmap_request.response;

    if (map->entries == NULL || map->entry_count == 0) {
        draw_text(framebuffer, 20, 100,
                  "INVALID MEMORY MAP!", 0xFF0000);
        hcf();
    }

    uint64_t total_usable = 0;
    uint64_t usable_regions = 0;

    for (uint64_t i = 0; i < map->entry_count; i++) {
        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            continue;

        if (entry->type == LIMINE_MEMMAP_USABLE) {
            total_usable += entry->length;
            usable_regions++;
        }
    }

    char number[21];

    draw_text(framebuffer, 20, 30, "D.eSystem 7 - Memory Map", 0xFFFFFF);

    u64_to_string(map->entry_count, number);
    draw_text(framebuffer, 20, 60, "Memory regions:", 0xFFFFFF);
    draw_text(framebuffer, 200, 60,
              number, 0x00FF00);

    u64_to_string(usable_regions, number);
    draw_text(framebuffer, 20, 80, "Usable regions:", 0xFFFFFF);
    draw_text(framebuffer, 200, 80,
              number, 0x00FF00);

    u64_to_string(total_usable / (1024 * 1024), number);
    draw_text(framebuffer, 20, 100, "Usable RAM (MiB):", 0xFFFFFF);
    draw_text(framebuffer, 200, 100,
              number, 0x00FF00);

        // HHDM status and offset
    draw_text(framebuffer, 20, 120, "HHDM offset:", 0xFFFFFF);

    if (hhdm_request.response == NULL) {
        draw_text(framebuffer, 200, 120, "NOT AVAILABLE", 0xFF0000);
    } else {
        char hhdm_offset[19];

        u64_to_hex(hhdm_request.response->offset,
                   hhdm_offset);

        draw_text(framebuffer, 200, 120,
                  hhdm_offset, 0x00FF00);

        uint64_t test_virtual;
        if (hhdm_phys_to_virt(0x1000, &test_virtual)) {

            char test_address[19];

            u64_to_hex(test_virtual, test_address);

            draw_text(framebuffer, 400, 120,"TEST:", 0xFFFFFF);

            draw_text(framebuffer, 460, 120, test_address, 0x00FF00);
        } else {
            draw_text(framebuffer, 400, 120, "HHDM test failed!!", 0x00FF00);
        }

        uint64_t overflow_result = 0;


        bool overflow_rejected = !hhdm_phys_to_virt(UINT64_MAX, &overflow_result);
        draw_text(framebuffer, 700, 120, "OVERFLOW:", 0xFFFFFF);
        if (overflow_rejected) {

            draw_text(framebuffer, 820, 120, "REJECTED", 0x00FF00);
        } else {
            
            draw_text(framebuffer, 820, 120,"ACCEPTED!", 0xFF0000);
        }


    }

    draw_text(framebuffer, 20, 140,
              "ENTRY", 0x00FFFF);
    draw_text(framebuffer, 100, 140,
              "BASE ADDRESS", 0x00FFFF);
    draw_text(framebuffer, 340, 140,
              "LENGTH", 0x00FFFF);
    draw_text(framebuffer, 580, 140,
              "TYPE", 0x00FFFF);

    uint64_t max_rows = 0;

    if (framebuffer->height > 160) {
        max_rows = (framebuffer->height - 160) / 16;
    }

    if (max_rows > map->entry_count)
        max_rows = map->entry_count;

    for (uint64_t i = 0; i < max_rows; i++) {
        struct limine_memmap_entry *entry = map->entries[i];

        if (entry == NULL)
            continue;

        char index[21];
        char base[19];
        char length[19];

        u64_to_string(i, index);
        u64_to_hex(entry->base, base);
        u64_to_hex(entry->length, length);

        int y = 160 + (int)(i * 16);

        draw_text(framebuffer, 20, y, index, 0xFFFFFF);
        draw_text(framebuffer, 100, y, base, 0xFFFFFF);
        draw_text(framebuffer, 340, y, length, 0xFFFFFF);
        draw_text(framebuffer, 580, y,
                  memmap_type_name(entry->type), 0x00FF00);
    }

    if (max_rows < map->entry_count) {
        draw_text(framebuffer, 20,
                  framebuffer->height - 20,
                  "MORE MEMORY MAP ENTRIES NOT DISPLAYED",
                  0xFFAA00);
    }
}

void kmain(void) {

    

    //if (disk_request.response == NULL || disk_request.response->disk_count < 1) {
    //    hcf();
   //}

    
    
    if (LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision) == false) {
        hcf();
    }

    if (framebuffer_request.response == NULL
     || framebuffer_request.response->framebuffer_count < 1) {
        hcf();
    }

    framebuffer = framebuffer_request.response->framebuffers[0];
    //volatile uint32_t *fb = framebuffer->address;
    fb = (uint32_t*)framebuffer->address; 

    //uint64_t firmware_check = get_boot_mode();

    //if (firmware_check == BOOT_MODE_UEFI) {

    //} else {
    //    boot_mode_unsuported();

    //}

//boot_logo(framebuffer);
memory_map_info();
sleep(4000);
clear_screen(framebuffer, 0x000000);
boot_logo(framebuffer);
sleep(3000);

if (module_request.response == NULL ||
module_request.response->module_count < 1) {
draw_text(framebuffer, 0, 80,
"No Limine module found!", 0xFF0000);
hcf();
}

struct limine_file *mod =
module_request.response->modules[0];

if (mod == NULL || mod->address == NULL || mod->size < 512) {
draw_text(framebuffer, 0, 100,
"Invalid FAT32 module!", 0xFF0000);
hcf();
}

fs_image = mod->address;
fs_image_size = mod->size;


g_bpb = fat32_read_bpb();

if (g_bpb.bytes_per_sector != 512) {
draw_text(framebuffer, 0, 120,
"FAT32 BPB INIT FAILED!", 0xFF0000);
hcf();
}

sleep(3000);


    if (firmware_type_request.response->firmware_type == LIMINE_FIRMWARE_TYPE_EFI64) {
        setup_yes_no = 1;
        kernel_loop();

        // UEFI
    } else if (firmware_type_request.response->firmware_type == LIMINE_FIRMWARE_TYPE_X86BIOS) {

        draw_text(framebuffer, 0, 40, "Runing in legacy Mode", 0xFF0000);
        draw_text(framebuffer, 0, 50, "You are runing D.eSystem with Legacy BIOS!! All the new features which require the UEFI firmware will be disabled!!", 0xFFFFFF);
        draw_text(framebuffer, 0, 60, "To use UEFI turn CSM/Legacy_mode in your BIOS settings off.", 0xFFFFFF);
        sleep(5000);

        
        setup_yes_no = 1;
        kernel_loop();
        //ui_mode = 2;
        //boot_mode_unsuported();
    // Legacy BIOS
    }

    if (feature_level = 7) {

    }else {
        draw_text(framebuffer, 0, 70, "Boot rejected!!", 0xFF0000);
        draw_text(framebuffer, 0, 80, "D.Kernel 1.x.x noticed that youre not booting D.eSystem 7.", 0xFF0000);
        hcf();

    }
    //setup_yes_no = 1;
    //Skernel_loop();


}


void kernel_loop() {

    while (1) {
        
        for (size_t y = 0; y < framebuffer->height; y++) {
            for (size_t x = 0; x < framebuffer->width; x++) {
                fb[y * (framebuffer->pitch / 4) + x] = 0x202020;
            }
        }

        if (setup_yes_no == 1) {
            run_setup_start();
        } else {
            if (ui_mode == 1) {
                ui_mode_2 = ui_mode;
                ui_desktop();
            } else if (ui_mode == 2) {
                ASCII_desktop_ui();
            } else {
                ui_panic();

            }

            print_main_ui();

            char key = 0;
            while (key == 0) {
                key = ps2_read_key();
            }

            if (key == '4') {
                D_e_Sys_v_run();
            } else if (key == '2') {
                app_calculator_run();
            } else if (key == '3') {
                run_clock_d_elec();
            } else if (key == '5') {
                open_d_e_shell();
            } else if (key == '6') {
                file_viewer_open();
            } else if (key == '7') {
                open_debug();
            }
        }
    
}

}

 

void ASCII_desktop_home(struct limine_framebuffer *framebuffer) {


    

            

    //ui_desktop();
    //xhci_full_init();
    
    
    

    char key = 0;

    //main menu input
    while(key == 0) {
        key = ps2_read_key();
    }

    if (key == '1') {
        draw_text(framebuffer, 500, 130, "Shutdown selected", 0xFFFFFF);
        shutdown_computer();

    } else if (key == '2') {
        app_calculator_run();
        
    } else if (key == '3') {

        run_clock_d_elec();

    } else if (key == '4') {
        D_e_Sys_v_run();
    } else if (key == '5') {
        int shell_open = 0;
        shell_open = 1;
        d_e_shell_ui();


        //sd_e_shell();

    } else if (key == '6') {
        run_thunder_calc();
    }
    
}

//void shutdown_computer() {
//    acpi_shutdown();

//}

//fs mount

int fs_mount(void* image) {

    if(!image) return -1;
    uint8_t *img = (uint8_t *)image;
    
    //read the superblock
    memcpy(&superblock, img, sizeof(struct superblock));

    if (superblock.magic != 0xDE5006) {
        return -2;
    }


    //read inode table
    uint8_t * inode_table_addr = img + superblock.inode_table_start * FS_BLOCK_SIZE;
    memcpy(inodes, inode_table_addr, sizeof(inodes));

    return 0;
}


void ASCII_desktop_ui(){
    //ASCII interface fr homescreen
    clear_screen(framebuffer, 0x000000);
    draw_text(framebuffer, 500,100,  "----------------------------------------", 0xFFFFFF);
    draw_text(framebuffer, 500, 110, "| hold powerswitch to shutdown         |", 0xFFFFFF);
    draw_text(framebuffer, 500, 120, "| 2: calculator                        |", 0xFFFFFF);
    draw_text(framebuffer, 500, 130, "| 3: clock                             |", 0xFFFFFF);
    draw_text(framebuffer, 500, 140, "| 4: D.eSystem version                 |", 0xFFFFFF);
    draw_text(framebuffer, 500, 150, "| 5: D.eShell                          |", 0xFFFFFF);
    draw_text(framebuffer, 500, 160, "| 6: Files                             |", 0xFFFFFF);
    draw_text(framebuffer, 500, 170, "----------------------------------------", 0xFFFFFF);

}


void ui_panic() {
    clear_screen(framebuffer, 0xFF0000);
    draw_text(framebuffer, 500, 150, "An UI errror hapended,press 1 to start text interface!!", 0xFFFFFF);
    char key = 0;
    while (key == 0) {
        key = ps2_read_key();
    }
    if(key == '1') {
        ui_mode = 2;
        ASCII_desktop_ui();
    }
}


void boot_mode_unsuported() {
    clear_screen(framebuffer, 0x000000);
    draw_text(framebuffer, 500, 50, "Legacy BIOS not supported!! Please use UEFI firmware!!", 0xFFFFFF);
}



void boot_logo(struct limine_framebuffer *fb) {
    uint32_t W = fb->width;
    uint32_t H = fb->height;

    uint32_t icon_w = 100;
    uint32_t icon_h = 100;
    uint32_t x = (W / 2) - (icon_w / 2) - 500;
    uint32_t y = (H * 1) / 4 - (icon_h / 2);

    draw_rect(fb, x + 500, y, 200, 20, 0xFF0000);
    draw_rect(fb, x + 680, y + 20, 20, 20, 0xFF0000);
    draw_rect(fb, x + 660, y + 40, 20, 20, 0xFF0000);
    draw_rect(fb, x + 640, y + 60, 20, 20, 0xFF0000);
    draw_rect(fb, x + 620, y + 80, 20, 20, 0xFF0000);
    draw_rect(fb, x + 600, y + 100, 20, 20, 0xFF0000);
    draw_rect(fb, x + 580, y + 120, 20, 20, 0xFF0000);
    draw_rect(fb, x + 560, y + 140, 20, 20, 0xFF0000);

    draw_rect(fb, x + 540, y + 160, 20, 20, 0xFF0000);
    draw_rect(fb, x + 520, y + 180, 20, 20, 0xFF0000);
    //draw_rect(fb, x + 500, y + 200, 20, 20, 0xFF0000);

    
}










