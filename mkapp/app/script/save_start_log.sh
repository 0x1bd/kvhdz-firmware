#!/bin/sh
# run by the start screen if the menu does not show up

grep -q ' /mnt/extsd ' /proc/mounts || exit 1
FILE=/mnt/extsd/start-log.txt

{
	echo "version $(cat /mnt/app/version), up $(cat /proc/uptime)"
	ps
	echo "--- menu"
	for task in /proc/$(pidof HDZGOGGLE | cut -d ' ' -f 1)/task/*; do
		echo "$task $(grep State $task/status) $(cat $task/wchan) $(cat $task/syscall)"
		cat $task/stack
	done
	echo "--- output of the menu"
	tail -c 100000 /tmp/start.log
	echo "--- kernel"
	dmesg
} > $FILE 2>&1

sync
touch /tmp/start-log.saved
