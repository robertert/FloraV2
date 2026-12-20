"""Wspolne argumenty brokera dla narzedzi testowych (mosquitto_pub/sub, bez pip)."""


def add_broker_args(p):
    p.add_argument("-h", "--host", default="localhost")
    p.add_argument("-p", "--port", type=int, default=1883)
    p.add_argument("-u", "--user")
    p.add_argument("-P", "--password")
    p.add_argument("--cafile", help="certyfikat CA dla TLS (port 8883)")
    p.add_argument("--robot", default="robot1")


def broker_args(a):
    out = ["-h", a.host, "-p", str(a.port)]
    if a.user:
        out += ["-u", a.user]
    if a.password:
        out += ["-P", a.password]
    if a.cafile:
        out += ["--cafile", a.cafile]
    return out
