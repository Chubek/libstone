port console : 1;
int poll(void) {
    send console, "ready";
    return receive(console);
}
