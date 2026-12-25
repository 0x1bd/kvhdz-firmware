#!/bin/sh
{
echo "#######################################"

PLATFORM="$(cat /mnt/app/platform)"
#PLATFORM=HDZGOGGLE
#PLATFORM=HDZGOGGLE2
#PLATFORM=HDZBOXPRO
PLATFORMfile=$PLATFORM
if [ "$PLATFORM" == "HDZGOGGLE2" ];then
  # work around goggle2 firmware file names matching goggle v1 firmware file names
  PLATFORMfile=HDZGOGGLE
fi
TMP_DIR=/tmp/goggle_update
HDZ_BIN="$1"

TMP_RX_BIN="${TMP_DIR}/${PLATFORMfile}_RX.bin"
TMP_VA_BIN="${TMP_DIR}/${PLATFORMfile}_VA.bin"
WILDCARD_RX_BIN="${TMP_DIR}/${PLATFORMfile}_RX*.bin"
WILDCARD_VA_BIN="${TMP_DIR}/${PLATFORMfile}_VA*.bin"

if [ $PLATFORM == "HDZGOGGLE" ]; then
	WILDCARD_HDZ_BIN="/mnt/extsd/HDZERO_GOGGLE-*.bin"
elif [ $PLATFORM == "HDZGOGGLE2" ]; then
	WILDCARD_HDZ_BIN="/mnt/extsd/HDZERO_GOGGLE2-*.bin"
elif [ $PLATFORM == "HDZBOXPRO" ]; then
	WILDCARD_HDZ_BIN="/mnt/extsd/HDZERO_BOXPRO*.bin"	
fi

TMP_READBACK="${TMP_DIR}/readback.bin"
CHIP_FAILED=0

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

function disconnect_fpga_flash()
{
	echo "1">/sys/class/gpio/gpio258/value
}

function connect_fpga_flash()
{
	echo "0">/sys/class/gpio/gpio258/value
}

function file_md5()
{
	( md5sum "$1" || /mnt/app/services/busybox/busybox md5sum "$1" ) 2>/dev/null | cut -d " " -f 1
}

# Copy the start of a chip to a file. In small pieces, because the driver of the
# VA flash fails when more is read at once (mtd_debug read does that).
# eg: read_mtd /dev/mtdX size file
function read_mtd()
{
	blocks=$(($2 / 4096))
	rest=$(($2 % 4096))
	rm -f $3 $3.rest
	dd if=$1 of=$3 bs=4096 count=$blocks || return 1
	if [ $rest -gt 0 ]; then
		mtd_debug read $1 $((blocks * 4096)) $rest $3.rest || return 1
		cat $3.rest >> $3
		rm -f $3.rest
	fi
	[ `ls -l $3 | awk '{print $5}'` == $2 ]
}

# read the chip back and compare it with the file
# return: 0 = same, 1 = different, 2 = could not be checked
# eg: check_mtd_content /dev/mtdX bin-file
function check_mtd_content()
{
	want=`file_md5 $2`
	if [ -z "$want" ]; then
		echo "$1 can not be checked, no md5sum"
		return 2
	fi

	if ! read_mtd $1 `ls -l $2 | awk '{print $5}'` ${TMP_READBACK}; then
		echo "$1 can not be checked, read error"
		rm -f ${TMP_READBACK} ${TMP_READBACK}.rest
		return 2
	fi
	got=`file_md5 ${TMP_READBACK}`
	rm -f ${TMP_READBACK}

	if [ "$want" == "$got" ]; then
		echo "$1 content is ok"
		return 0
	fi
	echo "$1 content is WRONG"
	return 1
}

# eg: check_mtd_write /dev/mtdX required-size bin-file
function check_mtd_write()
{
	filesize=`ls -l $3 | awk '{print $5}'`
	mtd_info=`mtd_debug info $1`
	echo "$mtd_info"
	mtdsize=`echo "$mtd_info" | grep mtd.size | grep "($2)"`
	if [ -z "$mtdsize" ]; then
		echo "$1 size is NOT ($2) !"
		return 1
	fi

	echo "$1 size is ($2)"
	mtdsizeB=`echo "$mtdsize" |cut -d " " -f 3`
	echo mtd_debug erase $1 0 $mtdsizeB
	mtd_debug erase $1 0 $mtdsizeB
	echo mtd_debug write $1 0 $filesize $3
	mtd_debug write $1 0 $filesize $3
	written=$?

	check_mtd_content $1 $3
	case $? in
	0) return 0 ;;
	2) return $written ;; # not known, trust the write command
	*) return 1 ;;
	esac
}

# same arguments as check_mtd_write, tries a second time if the first one failed
function write_chip()
{
	check_mtd_write $1 $2 $3 && return 0
	echo "$1 failed, trying again"
	sleep 1
	check_mtd_write $1 $2 $3 && return 0
	echo "$1 failed again"
	return 1
}

# official firmware files have no checksums, those are only checked for missing files
function check_files()
{
	[ -e ${TMP_DIR}/md5sums ] || return 0
	for f in ${TMP_DIR}/*.bin ${TMP_DIR}/*.tar; do
		want=`grep " ${f##*/}$" ${TMP_DIR}/md5sums | cut -d " " -f 1`
		if [ -z "$want" ] || [ "$want" != "`file_md5 $f`" ]; then
			echo "${f##*/} is damaged"
			return 1
		fi
	done
}

function untar_file()
{
	FILE_TARGET="$1"

	if [ ! -e ${TMP_DIR} ]
	then
		mkdir ${TMP_DIR}
	else
		rm ${TMP_DIR} -rf
		mkdir ${TMP_DIR}
	fi

	tar xf "${FILE_TARGET}" -C ${TMP_DIR} > /dev/null || return 1
	check_files || return 1
	mv ${WILDCARD_RX_BIN} ${TMP_RX_BIN}
	mv ${WILDCARD_VA_BIN} ${TMP_VA_BIN}
	mv ${TMP_DIR}/hdzgoggle_app_ota*.tar ${TMP_DIR}/hdzgoggle_app_ota.tar

	# everything must be there and readable before any flash is erased
	[ -s ${TMP_RX_BIN} ] && [ -s ${TMP_VA_BIN} ] && \
		tar tf ${TMP_DIR}/hdzgoggle_app_ota.tar > /dev/null || return 1

	want=`tar xf ${TMP_DIR}/hdzgoggle_app_ota.tar app.fex.md5 -O`
	[ -n "$want" ] && [ "$want" == "`tar xf ${TMP_DIR}/hdzgoggle_app_ota.tar app.fex -O | md5sum | cut -d " " -f 1`" ]
}
 

function update_rx()
{
	echo "find RX update file, start update"
	gpio_export
	gpio_set_reset
	insmod /mnt/app/ko/w25q128.ko
	write_chip /dev/mtd8 1M ${TMP_RX_BIN} || CHIP_FAILED=1
	sleep 1
	write_chip /dev/mtd9 1M ${TMP_RX_BIN} || CHIP_FAILED=1
	echo "update finish RX, running"
	gpio_clear_reset
	sleep 1
	rmmod /mnt/app/ko/w25q128.ko
}

function update_fpga()
{
	echo "find VA update file, start update"
	gpio_export
	gpio_set_reset
	disconnect_fpga_flash
	insmod /mnt/app/ko/w25q128.ko
	write_chip /dev/mtd10 16M ${TMP_VA_BIN} || CHIP_FAILED=1
	echo "update finish VA, running"
	gpio_clear_reset
	sleep 1
	rmmod /mnt/app/ko/w25q128.ko
}

# hdz_upgrade_app.sh is part of the system. Its exit code can't be used, it also
# fails after a good update if the image size is not a multiple of 512.
function update_app()
{
	ota=${TMP_DIR}/hdzgoggle_app_ota.tar
	app=/dev/by-name/app
	size=`tar tvf $ota app.fex | awk '{print $3}'`
	want=`tar xf $ota app.fex.md5 -O`
	blocks=$((size / 4096))

	for try in 1 2; do
		hdz_upgrade_app.sh
		got=`(dd if=$app bs=4096 count=$blocks; dd if=$app bs=1 skip=$((blocks * 4096)) count=$((size % 4096))) 2>/dev/null | md5sum | cut -d " " -f 1`
		if [ "$want" == "$got" ]; then
			echo "app content is ok"
			return 0
		fi
		echo "app content is WRONG"
		[ -e $ota ] || return 1
	done
	return 1
}

# If firmware file was NOT supplied then default to primary location for emergency restore
if [ -z "$HDZ_BIN" ]; then
	if [ `ls ${WILDCARD_HDZ_BIN} | grep bin | wc -l` -eq 1 ]
	then
		HDZ_BIN=`ls ${WILDCARD_HDZ_BIN}`
	fi
fi

if [ ! -z "$HDZ_BIN" ]; then
	echo "Flashing $HDZ_BIN"
	echo "0" > /tmp/progress_goggle
	echo "0"
	if ! untar_file "$HDZ_BIN"; then
		echo "firmware file is damaged or not for this goggle, nothing flashed"
		echo "bad file"
		exit 1
	fi
	# everything is extracted, make room for reading the chips back
	case "$HDZ_BIN" in
	/tmp/*) rm -f "$HDZ_BIN" ;;
	esac
	cp -f /mnt/app/setting.ini /mnt/UDISK/
	#disable it66021
	i2cset -y 3 0x49 0x10 0xff
	echo "1"
	echo "1" > /tmp/progress_goggle
	update_rx
	echo "6"
	echo "6" > /tmp/progress_goggle
	update_fpga
	if [ $CHIP_FAILED == 1 ]; then
		# keep the working app, so the update can be started again
		rm -f /mnt/UDISK/setting.ini
		beep_failure
		echo "chip failed"
		exit 1
	fi
 	echo "45"
	echo "45" > /tmp/progress_goggle
	if ! update_app; then
		beep_failure
		echo "app failed"
		exit 1
	fi
	echo "100"
	echo "100" > /tmp/progress_goggle
	echo "all done"
else
	echo "skip"
fi
exit
}
