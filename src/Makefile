CROSS=arm-none-eabi-
CF=-mcpu=cortex-m4 -mthumb -Os -ffreestanding -fno-builtin -fno-common -mfloat-abi=soft -Wall
OBJS=wrap.o target.o afsk.o aprs_parse.o station.o list_view.o detail_view.o dist.o
all: hook.bin
afsk.o: afsk.c afsk.h ; $(CROSS)gcc $(CF) -c afsk.c -o afsk.o
aprs_parse.o: aprs_parse.c aprs_parse.h station.h afsk.h ; $(CROSS)gcc $(CF) -c aprs_parse.c -o aprs_parse.o
station.o: station.c station.h ; $(CROSS)gcc $(CF) -c station.c -o station.o
list_view.o: list_view.c list_view.h station.h ; $(CROSS)gcc $(CF) -c list_view.c -o list_view.o
detail_view.o: detail_view.c detail_view.h station.h dist.h ; $(CROSS)gcc $(CF) -c detail_view.c -o detail_view.o
dist.o: dist.c dist.h ; $(CROSS)gcc $(CF) -c dist.c -o dist.o
target.o: target.c afsk.h station.h aprs_parse.h list_view.h detail_view.h dist.h ; $(CROSS)gcc $(CF) -c target.c -o target.o
wrap.o: wrap.S ; $(CROSS)gcc $(CF) -c wrap.S -o wrap.o
hook.elf: $(OBJS) link.ld ; $(CROSS)ld -T link.ld $(OBJS) -o hook.elf
hook.bin: hook.elf ; $(CROSS)objcopy -O binary hook.elf hook.bin
clean: ; rm -f *.o hook.elf hook.bin

# host unit tests (native compiler): decoder + parser + store + detail + distance + list
test: ; \
	cc -O2 -Wall -o /tmp/t_afsk    test_afsk.c    afsk.c aprs_parse.c station.c            -lm && /tmp/t_afsk    && \
	cc -O2 -Wall -o /tmp/t_aprs    test_aprs.c    aprs_parse.c station.c afsk.c          -lm && /tmp/t_aprs    && \
	cc -O2 -Wall -o /tmp/t_station test_station.c station.c                              -lm && /tmp/t_station && \
	cc -O2 -Wall -o /tmp/t_ownpos  test_ownpos.c  dist.c                                 -lm && /tmp/t_ownpos  && \
	cc -O2 -Wall -o /tmp/t_detail  test_detail.c  detail_view.c station.c dist.c         -lm && /tmp/t_detail  && \
	cc -O2 -Wall -o /tmp/t_lv      test_listview.c list_view.c  station.c dist.c         -lm && /tmp/t_lv
