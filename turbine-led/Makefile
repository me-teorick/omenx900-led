# turbine-led - rotating comet sweep for the HP OMEN X 900 front lighting
PREFIX      ?= $(HOME)/bin
SERVICE_DIR ?= /etc/systemd/system

all: turbine-led

turbine-led: turbine-led.c
	gcc -O2 -Wall -o $@ $< -lm

install: all
	install -Dm755 turbine-led $(PREFIX)/turbine-led

install-service: turbine-led.service
	sudo install -Dm644 turbine-led.service $(SERVICE_DIR)/turbine-led.service
	sudo systemctl daemon-reload

test: all
	./test.sh

uninstall:
	rm -f $(PREFIX)/turbine-led
	-sudo systemctl disable turbine-led 2>/dev/null
	sudo rm -f $(SERVICE_DIR)/turbine-led.service
	sudo systemctl daemon-reload

clean:
	rm -f turbine-led

.PHONY: all install install-service test uninstall clean
