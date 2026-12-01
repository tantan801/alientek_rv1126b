#!/bin/sh -e
[ -z "$DEBUG" ] || set -x
echo "########## live555-2024.05.15: configure ##########"
cd /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot
echo 'COMPILE_OPTS = $(INCLUDES) -I. -DSOCKLEN_T=socklen_t -D_LARGEFILE_SOURCE -D_LARGEFILE64_SOURCE -D_FILE_OFFSET_BITS=64  -O2 -g0 -D_FORTIFY_SOURCE=1 -DNO_STD_LIB -fPIC' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'C_COMPILER = /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/aarch64-buildroot-linux-gnu-gcc' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'CPLUSPLUS_COMPILER = /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/aarch64-buildroot-linux-gnu-g++' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'LINK = /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/aarch64-buildroot-linux-gnu-g++ -o' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'LINK_OPTS = -L. ' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'PREFIX = /usr' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
# Must have a whitespace at the end of LIBRARY_LINK, otherwise static link
# fails
echo 'LIBRARY_LINK = /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/aarch64-buildroot-linux-gnu-gcc -o ' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'LIBS_FOR_CONSOLE_APPLICATION = `/home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/pkg-config --libs openssl`' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
echo 'LIBS_FOR_LIVEMEDIA_LIB = `/home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/host/bin/pkg-config --libs openssl`' >> /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15/config.linux-with-shared-libraries
(cd /home/alientek/atk_dlrv1126b_linux6.1_sdk/buildroot/output/alientek_rv1126b/build/live555-2024.05.15; ./genMakefiles linux-with-shared-libraries)
