#!/bin/sh

PLATFORM="$(cat /mnt/app/platform)"

# shown by the start screen
function log_step()
{
	echo "start: $1" > /dev/kmsg
}

function insmod_all()
{
	insmod /mnt/app/ko/gpio_keys_hdzero.ko
	insmod /mnt/app/ko/rotary_encoder.ko
}

function setup_uart()
{
	echo 0x0300B098 0x00775577 > /sys/class/sunxi_dump/write
	echo 0x0300B0D8 0x22777777 > /sys/class/sunxi_dump/write
	echo 0x0300B0fc 0x35517751 > /sys/class/sunxi_dump/write
}

function config_uart_vdpo()
{
	setup_uart
	insmod_all

	# the start screen has already done the rest
	[ -e /tmp/splash.pid ] && [ -e /dev/fb0 ] && return

	dispw -x

	if [ $PLATFORM == "HDZGOGGLE" ]; then
		dispw -s vdpo 1080p50
	elif [ $PLATFORM == "HDZGOGGLE2" ]; then
		dispw -s vdpo 1080p50
	elif [ $PLATFORM == "HDZBOXPRO" ]; then
		dispw -s vdpo 720p60
	fi
}

# The system runs rc.log long before this script, if there is one
function install_splash()
{
	local file=/etc/init.d/rc.log
	local line='[ -x /mnt/app/script/splash.sh ] && /mnt/app/script/splash.sh > /dev/null 2>&1 &'

	[ -e $file ] && return
	# a half written file would stop the system from starting
	echo "$line" > $file.new && sync && [ "$(cat $file.new)" == "$line" ] && mv $file.new $file
	sync
}

function start_splash()
{
	if [ -e /mnt/extsd/HDZBOXPRO_VA.bin ]; then
		# the video chip gets a new file and restarts, the application has to set it up again
		[ -e /tmp/splash.pid ] && kill -9 $(cat /tmp/splash.pid)
		rm -f /tmp/splash.pid
	elif [ ! -e /tmp/splash.pid ]; then
		/mnt/app/script/splash.sh > /dev/null 2>&1 &
	fi
	install_splash
}

function write_flashes()
{
	# the chips restart after getting a new file
	RESTARTED=$(ls /mnt/extsd/HDZBOXPRO_VA.bin /mnt/extsd/HDZBOXPRO_RX.bin 2> /dev/null)
	/mnt/app/script/write_flashes.sh
}

function load_sensors()
{
	insmod /mnt/app/ko/mcp3021.ko
	usleep 2000
	insmod /mnt/app/ko/nct75.ko
	usleep 2000
}

function beep()
{
	echo "131">/sys/class/gpio/export
	echo "1">/sys/class/gpio/gpio131/value
	sleep 1
	echo "0">/sys/class/gpio/gpio131/value
}

function update_boot()
{
	if [ $PLATFORM == "HDZGOGGLE" ]; then
        local boot_file=/mnt/extsd/HDZG_BOOT.bin
        local os_file=/mnt/extsd/HDZG_OS.bin
    elif [ $PLATFORM == "HDZGOGGLE2" ]; then
        local boot_file=/mnt/extsd/HDZG_BOOT.bin
        local os_file=/mnt/extsd/HDZG_OS.bin
	elif [ $PLATFORM == "HDZBOXPRO" ]; then
        local boot_file=/mnt/extsd/HDZB_BOOT.bin
        local os_file=/mnt/extsd/HDZB_OS.bin
	fi

	if [ -e $boot_file ]; then
		export LD_LIBRARY_PATH=$LD_LIBRARY_PATH:/mnt/app
		/mnt/app/ota-burnuboot $boot_file
		rm $boot_file
		fw_setenv hdzero_update "sprite_update"
		fw_setenv bootcmd "run hdzero_update setargs_nor boot_normal"
		beep
	elif [ -e $os_file ]; then
		rm $os_file
		beep
	fi
}

echo "0 4 1 7">/proc/sys/kernel/printk

log_step "buttons and display"
#config UART and VDPO
config_uart_vdpo

if [ $PLATFORM == "HDZBOXPRO" ]; then
	start_splash
fi

# the start screen must not call this stuck
touch /tmp/flashing
log_step "looking for chip files on the SD card"
#check boot&os file, update if exist
update_boot

#auto write HDZERO_TX.bin / HDZERO_RX.bin /HDZERO_VA.bin when bootup if they are exist on SD card
write_flashes
rm -f /tmp/flashing

log_step "sensors"
#load driver 
if [ $PLATFORM != "HDZBOXPRO" ] || [ -n "$RESTARTED" ]; then
	sleep 1
fi
load_sensors
# the drivers look for their sensor only once, the fan needs the temperature
if [ $PLATFORM == "HDZBOXPRO" ] && [ ! -e /sys/bus/iio/devices/iio:device0 ]; then
	sleep 1
	rmmod nct75
	rmmod mcp3021
	load_sensors
fi

#set Microphone Bias Control Register
aww 0x050967c0 0x110e6100

log_step "recorder"
#record process
source /mnt/app//app/record/record-env.sh
if [ -e /mnt/extsd/RECORD.log ]; then
	/mnt/app/app/record/record > /mnt/extsd/RECORD.log 2>&1 &
else
	/mnt/app/app/record/record &
fi

log_step "SD card log"
/mnt/app/script/sdstat_log_backup.sh

	#system led
if [ $PLATFORM == "HDZGOGGLE" ]; then
	/mnt/app/script/system_daemon.sh &
elif [ $PLATFORM == "HDZGOGGLE2" ]; then
	/mnt/app/script/system_daemon.sh &
fi

#external services
if [ ! -z $(ls -1 /mnt/extsd/hdzgoggle-services-* 2> /dev/null) ]; then
	if [ -e /mnt/extsd/SERVICES.log ]; then
		/mnt/app/services/install.sh > /mnt/extsd/SERVICES.log 2>&1 &
	else
		/mnt/app/services/install.sh &
	fi
elif [ -e /mnt/app/services/startup.sh ]; then
	if [ -e /mnt/extsd/SERVICES.log ]; then
		/mnt/app/services/startup.sh > /mnt/extsd/SERVICES.log 2>&1 &
	else
		/mnt/app/services/startup.sh &
	fi
fi

log_step "menu"
#start applicaion
if [ -e /mnt/extsd/develop.sh ]; then
	/mnt/extsd/develop.sh
else
	# not to the SD card: it would stay in use during the check and block the menu
	if [ $PLATFORM == "HDZBOXPRO" ]; then
		START_LOG=1 /mnt/app/app/HDZGOGGLE >> /tmp/start.log 2>&1 &
	else
		/mnt/app/app/HDZGOGGLE > /dev/null 2>&1 &
	fi
fi
