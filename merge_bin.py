import os
Import("env")

def merge_bin(source, target, env):
    # Pfade zu den Binaries
    build_dir = env.subst("$BUILD_DIR")
    firmware = os.path.join(build_dir, "firmware.bin")
    partitions = os.path.join(build_dir, "partitions.bin")
    bootloader = os.path.join(build_dir, "bootloader.bin")
    
    # Ausgabedatei
    merge_file = os.path.join(build_dir, "factory_image.bin")
    
    # Flash-Offset Adressen für ESP32-S2 (Standard)
    # Bootloader: 0x1000
    # Partitions: 0x8000
    # App:        0x10000
    
    cmd = " ".join([
        "$PYTHONEXE",
        "\"$PROJECT_PACKAGES_DIR/tool-esptoolpy/esptool.py\"",
        "--chip esp32s2",
        "merge_bin",
        "-o", merge_file,
        "--flash_mode dio",
        "--flash_freq 40m",
        "--flash_size 4MB",
        "0x1000", bootloader,
        "0x8000", partitions,
        "0x10000", firmware
    ])
    
    print(f"Generating factory image: {merge_file}")
    env.Execute(cmd)

env.AddPostAction("$BUILD_DIR/firmware.bin", merge_bin)
