#!/bin/sh

source /mnt/app/app/record/record-env.sh
/mnt/app/app/record/gogglecmd -rec quit
/mnt/app/app/record/gogglecmd -sds quit

if [ -e /mnt/extsd/resource ]; then
    cp -r /mnt/extsd/resource /tmp/
fi
sleep 2

echo "Umounting SD Card"
umount /mnt/extsd
if [ $? -eq 0 ]; then
    echo "Umounting SD Card: SUCCESS"
else
    echo "Umounting SD Card: FAILURE"
    # the card is still in use, changing it now would damage it
    echo "umount failed" > /tmp/mkfs.log
    echo 99 > /tmp/mkfs.result
    /mnt/app/app/record/record &
    /mnt/app/app/record/sdstat &
    exit 1
fi

DISKDEV=/dev/mmcblk0
BLKDEV=${DISKDEV}p1
if [ ! -b "$BLKDEV" ]; then
    BLKDEV=$DISKDEV
fi

rm -f /tmp/mkfs.result
mkfs.vfat -F 32 "$BLKDEV" -n "HDZERO" > /tmp/mkfs.log 2>&1
RESULT=$?
echo "mkfs result: $RESULT" >> /tmp/mkfs.log
echo $RESULT > /tmp/mkfs.result

# mkfs keeps the type of the partition. New cards say exFAT there (07) and a Mac
# can't open them after formatting, FAT32 is 0c.
BUSYBOX=/mnt/app/services/busybox/busybox
if [ $RESULT -eq 0 ] && [ "$BLKDEV" != "$DISKDEV" ]; then
    TYPE=$(dd if=$DISKDEV bs=1 skip=450 count=1 2>/dev/null | $BUSYBOX hexdump -v -e '1/1 "%02x"')
    if [ "$TYPE" == "07" ]; then
        printf '\014' | dd of=$DISKDEV bs=1 seek=450 count=1 conv=notrunc >> /tmp/mkfs.log 2>&1
        sync
        $BUSYBOX blockdev --rereadpt $DISKDEV >> /tmp/mkfs.log 2>&1
    fi
fi

echo "Mounting SD Card"
mount "$BLKDEV" /mnt/extsd
if [ $? -eq 0 ]; then
    echo "Mounting SD Card: SUCCESS"
else
    echo "Mounting SD Card: FAILURE"
fi
sleep 1

if [ -e /tmp/resource ]; then
    cp -r /tmp/resource /mnt/extsd/
    rm -rf /tmp/resource
fi

/mnt/app/app/record/record &
/mnt/app/app/record/sdstat &

