import socket, subprocess, sys, threading, tempfile, pathlib
with socket.socket() as listener:
    listener.bind(('127.0.0.1',0));listener.listen(1);listener.settimeout(8)
    port=listener.getsockname()[1]; result=[]
    def server():
        try:
            with listener.accept()[0] as c:
                c.settimeout(5); data=b''
                while True:
                    b=c.recv(4096)
                    if not b: break
                    data+=b
                result.append(data);c.sendall(b'reply\r\n')
        except Exception as e: result.append(e)
    t=threading.Thread(target=server);t.start()
    try:
        with tempfile.TemporaryDirectory() as d:
            script=pathlib.Path(d)/'client.tcl'
            script.write_text(f'''set s [socket -myaddr 127.0.0.1 127.0.0.1 {port}]
puts $s hello
flush $s
chan close $s write
set line [gets $s]
close $s
if {{$line ne "reply"}} {{error "bad reply: $line"}}
''')
            p=subprocess.run([sys.argv[1],str(script)],text=True,capture_output=True,timeout=10)
            assert p.returncode==0,p.stderr
    finally:t.join(10)
    assert result==[b'hello\r\n'],result
