gcc fb2ami.c ps_protocol.c -o fb2ami \
  -O3 -mcpu=cortex-a53 -ftree-vectorize \
  -lbcm_host

taskset 0x8 sudo ./fb2ami
