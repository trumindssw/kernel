Execution Steps
1. Open the terminal and go to the project directory:
   cd ~/character_driver
2. Build the kernel module:
   make
3. Load the module:
   sudo insmod character_driver.ko
4. Check the procfs entries:
   ls /proc/C1/
5. View the activity output:
   sudo dmesg -w
6. Check the status and last execution time:
   cat /proc/C1/Act1
   cat /proc/C1/Act2
7. Disable an activity:
   echo disable | sudo tee /proc/C1/Act1
8. Enable an activity:
   echo enable | sudo tee /proc/C1/Act1
9. Unload the module:
   sudo rmmod character_driver
10. Clean the generated build files:
    make clean
