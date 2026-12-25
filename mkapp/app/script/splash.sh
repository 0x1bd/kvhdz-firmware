#!/bin/sh

# same pins as setup_uart in rc.sh
echo 0x0300B098 0x00775577 > /sys/class/sunxi_dump/write
echo 0x0300B0D8 0x22777777 > /sys/class/sunxi_dump/write
echo 0x0300B0fc 0x35517751 > /sys/class/sunxi_dump/write

exec /mnt/app/app/splash
