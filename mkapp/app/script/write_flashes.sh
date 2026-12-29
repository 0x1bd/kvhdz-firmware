#!/bin/sh

PLATFORM="$(cat /mnt/app/platform)"
#PLATFORM=HDZGOGGLE
#PLATFORM=HDZGOGGLE2
#PLATFORM=HDZBOXPRO
PLATFORMfile=$PLATFORM
if [ "$PLATFORM" == "HDZGOGGLE2" ];then
  # work around goggle2 firmware file names matching goggle v1 firmware file names
  PLATFORMfile=HDZGOGGLE
fi
VAbin=/mnt/extsd/${PLATFORMfile}_VA.bin
RXbin=/mnt/extsd/${PLATFORMfile}_RX.bin
VAcount=1
VAwrites=0
RXcount=2
RXwrites=0
READBACK=/tmp/readback.bin
LOG=/mnt/extsd/write_flashes.log

function gpio_export()
{
       if [ ! -f /sys/class/gpio/gpio224/direction ];  then 
	  echo "224">/sys/class/gpio/export
        fi                                                                      
        if [ ! -f /sys/class/gpio/gpio228/direction ];  then 
	  echo "228">/sys/class/gpio/export
        fi                                                                      
        if [ ! -f /sys/class/gpio/gpio258/direction ];  then 
	  echo "258">/sys/class/gpio/export
        fi                                                                      
        if [ ! -f /sys/class/gpio/gpio131/direction ];  then 
	  echo "131">/sys/class/gpio/export
	fi
	echo "out">/sys/class/gpio/gpio224/direction
	echo "out">/sys/class/gpio/gpio228/direction
	echo "out">/sys/class/gpio/gpio258/direction
	echo "out">/sys/class/gpio/gpio131/direction
}

function beep()
{
	if [ ! -z "$1" ];then
	delay=$1
	else
	delay=1
	fi
	echo "1">/sys/class/gpio/gpio131/value
	sleep $delay
	echo "0">/sys/class/gpio/gpio131/value
}

function beep_success()
{
	beep 0.1
	sleep 0.5
	beep 0.05
	sleep 1
}

function beep_failure()
{
	beep 1
	sleep 0.5
	beep 1
	sleep 0.5
	beep 0.05
	sleep 1
}

function disconnect_fpga_flash()
{
	echo "1">/sys/class/gpio/gpio258/value
}

function connect_fpga_flash()
{
	echo "0">/sys/class/gpio/gpio258/value
}

function gpio_set_reset()
{
	echo "0">/sys/class/gpio/gpio224/value
	echo "1">/sys/class/gpio/gpio228/value
}

function gpio_clear_reset()
{
	echo "1">/sys/class/gpio/gpio224/value
	echo "0">/sys/class/gpio/gpio228/value
}

function file_md5()
{
	( md5sum "$1" || /mnt/app/services/busybox/busybox md5sum "$1" ) 2>/dev/null | cut -d " " -f 1
}

# Copy a part of a chip to a file. In small pieces, because the driver of the
# VA flash fails when more is read at once (mtd_debug read does that).
# eg: read_mtd /dev/mtdX offset size file
function read_mtd()
{
	blocks=$(($3 / 4096))
	rest=$(($3 % 4096))
	rm -f $4 $4.rest
	dd if=$1 of=$4 bs=4096 skip=$(($2 / 4096)) count=$blocks || return 1
	if [ $rest -gt 0 ]; then
		mtd_debug read $1 $(($2 + blocks * 4096)) $rest $4.rest || return 1
		cat $4.rest >> $4
		rm -f $4.rest
	fi
	[ `ls -l $4 | awk '{print $5}'` == $3 ]
}

# write a file and compare the chip with it
# eg: write_part /dev/mtdX offset bin-file
function write_part()
{
	filesize=`ls -l $3 | awk '{print $5}'`
	echo mtd_debug write $1 $2 $filesize $3
	mtd_debug write $1 $2 $filesize $3
	written=$?

	want=`file_md5 $3`
	if [ -z "$want" ] || ! read_mtd $1 $2 $filesize $READBACK; then
		echo "$1 can not be checked"
		rm -f $READBACK $READBACK.rest
		return $written
	fi
	got=`file_md5 $READBACK`
	rm -f $READBACK

	if [ "$want" != "$got" ]; then
		echo "$1 content is WRONG"
		return 1
	fi
	echo "$1 content is ok"
}

function write_chip()
{
	mtd_info=`mtd_debug info $1`
	echo "$mtd_info"
	mtdsize=`echo "$mtd_info" | grep mtd.size | grep "($2)"`
	if [ -z "$mtdsize" ]; then
		echo "$1 size is NOT ($2) !"
		return 1
	fi
	mtdsizeB=`echo "$mtdsize" | cut -d " " -f 3`
	echo mtd_debug erase $1 0 $mtdsizeB
	mtd_debug erase $1 0 $mtdsizeB

	write_part $1 0 $3 || return 1
	if [ "$PLATFORM" == "HDZGOGGLE2" ] && [ "$3" == "$VAbin" ]; then
		# write secondary VA firmware for goggle 2
		write_part $1 8388608 $3 || return 1
	fi
}

# An interrupted copy has no end. All VA files end with the same 20 bytes, RX files with one of two 8 byte endings.
# Files with a new ending need the md5sums file from the same update next to them.
function is_complete()
{
	sum=`file_md5 $1`
	[ -n "$sum" ] && grep -q "^$sum " /mnt/extsd/md5sums 2>/dev/null && return 0

	count=8
	[ "$1" == "$VAbin" ] && count=20
	filesize=`ls -l $1 | awk '{print $5}'`
	[ "$filesize" -gt $count ] || return 1
	dd if=$1 of=$READBACK bs=1 skip=$((filesize - count)) count=$count 2>/dev/null
	end=`file_md5 $READBACK`
	rm -f $READBACK
	if [ "$1" == "$VAbin" ]; then
		[ "$end" == "724c8fb27dfaf8274b89c907d84163d9" ]
	else
		[ "$end" == "8590759a7f0b9bc0036d182c12950771" ] || [ "$end" == "48b05ee0f98d7a01ee11dac7a03d2ec7" ]
	fi
}

# eg: check_mtd_write /dev/mtdX required-size bin-file
function check_mtd_write()
{
	if ! is_complete $3; then
		echo "$3 is not complete or not a chip file, $1 is not changed"
		beep_failure
		return 1
	fi

	if ! write_chip $1 $2 $3; then
		echo "$1 failed, trying again"
		sleep 1
		if ! write_chip $1 $2 $3; then
			echo "$1 failed again"
			beep_failure
			return 1
		fi
	fi

	beep_success
	if [ "$3" == "$VAbin" ]; then
		VAwrites=$((VAwrites + 1))
	fi
	if [ "$3" == "$RXbin" ]; then
		RXwrites=$((RXwrites + 1))
	fi
}

echo "<<<<-------------------------------------------------------------------->>>>"

if [ -e $VAbin ] || [ -e $RXbin ]; then
	( : > $LOG ) 2>/dev/null && exec > $LOG 2>&1
	gpio_export
 	beep 1
fi

if [ -e $VAbin ]
then
    echo "find VA update file, start update"
    gpio_set_reset
    disconnect_fpga_flash
	sleep 1
    insmod /mnt/app/ko/w25q128.ko

	touch /tmp/update.ing
    # normally the VA is mounted at /dev/mtd10 
    #	check_mtd_write /dev/mtd8 16M $VAbin
    #	check_mtd_write /dev/mtd9 16M $VAbin
	check_mtd_write /dev/mtd10 16M $VAbin
	rm /tmp/update.ing -rf

	if [ "$VAwrites" == "$VAcount" ]; then
		if [ ! -f /mnt/extsd/DONOTREMOVE.txt ]; then
			rm $VAbin -rf
		fi
	fi

    echo "update finish $VAwrites VA, running"
    gpio_clear_reset
	sleep 1
    rmmod /mnt/app/ko/w25q128.ko
else
    echo "no VA update file,skip" 
fi

if [ -e $RXbin ]; then
    echo "find RX update file, start update"
    gpio_set_reset
	sleep 1
    insmod /mnt/app/ko/w25q128.ko
    # normally rx1 is /dev/mtd8 and rx0 is /dev/mtd9
	check_mtd_write /dev/mtd8 1M $RXbin
	check_mtd_write /dev/mtd9 1M $RXbin
    # check_mtd_write /dev/mtd10 1M $RXbin

	if [ "$RXwrites" == "$RXcount" ]; then
		if [ ! -f /mnt/extsd/DONOTREMOVE.txt ]; then
			rm $RXbin -rf
		fi
	fi

    echo "update finish $RXwrites RX, running"
    gpio_clear_reset
	sleep 1
    rmmod /mnt/app/ko/w25q128.ko
	beep 2
else
    echo "no RX update file,skip"
fi

echo "<<<<-------------------------------------------------------------------->>>>"
sync
