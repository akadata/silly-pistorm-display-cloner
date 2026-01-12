gcc fb2hiami.c ps_protocol.c -o fb2hiami -O3 -lbcm_host
#taskset 0x8 sudo ./fb2hiami
