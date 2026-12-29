"""Publish the linked bootloader image as NowoBoot/NowoBoot.bin.

The linker script caps FLASH at 0x2800 bytes.  This post-action copies
PlatformIO's firmware.bin to a stable project-root name and repeats the size
check, guarding the application against a future linker-script change that
would permit silent overlap.
"""

Import("env")

from pathlib import Path
import shutil
import subprocess


BOOTLOADER_LIMIT_BYTES = 0x2800


def publish_bootloader_image(source, target, env):
    build_dir = Path(env.subst("$BUILD_DIR"))
    project_dir = Path(env.subst("$PROJECT_DIR"))
    firmware_bin = build_dir / "firmware.bin"

    if not firmware_bin.is_file():
        raise RuntimeError("Expected firmware.bin was not produced: %s" % firmware_bin)

    image_size = firmware_bin.stat().st_size
    if image_size > BOOTLOADER_LIMIT_BYTES:
        raise RuntimeError(
            "Bootloader image is %d bytes, exceeding the 0x%X-byte partition"
            % (image_size, BOOTLOADER_LIMIT_BYTES)
        )

    destination = project_dir / "NowoBoot.bin"
    shutil.copyfile(firmware_bin, destination)

    # Produce an Intel HEX image as well; J-Link and many programmers accept it
    # directly and it carries the 0x08000000 load address explicitly.
    firmware_elf = build_dir / "firmware.elf"
    objcopy = env.subst("$OBJCOPY")
    if objcopy and firmware_elf.is_file():
        subprocess.run(
            [objcopy, "-O", "ihex", str(firmware_elf), str(project_dir / "NowoBoot.hex")],
            check=True,
        )

    print(
        "NowoBoot image: %s (%d / %d bytes used, %d bytes free)"
        % (destination, image_size, BOOTLOADER_LIMIT_BYTES, BOOTLOADER_LIMIT_BYTES - image_size)
    )


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", publish_bootloader_image)
