#!/usr/bin/env python3
"""The USB port of a round console, which turned into a file device, becomes the serial line again. Linux, as root."""
import fcntl
import glob
import os
import struct
import sys

USBDEVFS_CONTROL = 0xC0185500
for path in glob.glob("/sys/bus/usb/devices/*/idProduct"):
    folder = os.path.dirname(path)
    read = lambda name: open(os.path.join(folder, name)).read().strip()
    if (read("idVendor"), read("idProduct")) != ("303a", "4022"):
        continue
    node = "/dev/bus/usb/%03d/%03d" % (int(read("busnum")), int(read("devnum")))
    line = os.open(node, os.O_RDWR)
    try:
        # vendor request 0x21 to the device, nothing with it, two seconds
        fcntl.ioctl(line, USBDEVFS_CONTROL, struct.pack("BBHHHIxxxxQ", 0x40, 0x21, 0, 0, 0, 2000, 0)[:24])
    except OSError as error:
        sys.exit("it did not answer: %s" % error)
    print("asked; speak to the serial line within 8 seconds, or it turns into a file device again")
    sys.exit(0)
sys.exit("no such device")
