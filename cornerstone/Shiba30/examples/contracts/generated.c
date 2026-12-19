#define CHANNEL 7
#sh_require CHANNEL
#sh_port console CHANNEL
#sh_scale KiB 1024
int capacity = KiB(4);
int read_byte(void) {
    send console, "starting";
    return receive(console);
}
