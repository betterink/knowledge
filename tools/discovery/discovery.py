"""Publish healthy Core instances on private IPv4 networks."""
import hashlib
import json
import os
import signal
import ssl
from http.client import HTTPException, HTTPSConnection
from ipaddress import IPv4Address, IPv4Network
from threading import Event

import ifaddr
from zeroconf import ServiceInfo, Zeroconf

SERVICE = '_knowledge._tcp.local.'
LAN = tuple(map(IPv4Network, ('10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16')))


def addresses(bind):
    return sorted({
        entry.ip
        for adapter in ifaddr.get_adapters()
        if not adapter.name.startswith(('docker', 'br-', 'veth', 'services'))
        for entry in adapter.ips
        if entry.is_IPv4 and bind in ('0.0.0.0', entry.ip)
        if any(IPv4Address(entry.ip) in network for network in LAN)
    })


def identity(health, certificate):
    fingerprint = hashlib.sha256(certificate).hexdigest()
    if not isinstance(health, dict) or health.get('status') != 'ok':
        raise ValueError('Core is not ready')
    if health.get('instance_id') != fingerprint:
        raise ValueError('Core health or certificate mismatch')
    return fingerprint


def probe(host, port):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname = False
    context.verify_mode = ssl.CERT_NONE
    connection = HTTPSConnection(host, port, timeout=2, context=context)
    try:
        connection.connect()
        certificate = connection.sock.getpeercert(binary_form=True)
        connection.request('GET', '/health')
        response = connection.getresponse()
        if response.status != 200:
            raise ValueError(f'Core returned HTTP {response.status}')
        return identity(json.loads(response.read(4096)), certificate)
    finally:
        connection.close()


def monitor(bind, port, name, stop):
    publisher = None
    current = None
    waiting = None
    try:
        while True:
            try:
                ips = addresses(bind)
                desired = (ips, probe(ips[0], port)) if ips else None
                reason = None if ips else f'No private LAN address for {bind}'
            except (OSError, HTTPException, ValueError) as error:
                reason = f'Core unavailable: {error}'
                desired = None

            if reason and reason != waiting:
                print(reason)
            waiting = reason
            if current != desired:
                if publisher:
                    publisher.close()
                    publisher = None
                    print('Advertisement withdrawn')
                if desired:
                    ips, fingerprint = desired
                    record = ServiceInfo(
                        SERVICE, f'{name}.{SERVICE}', port=port, parsed_addresses=ips,
                        server=f'knowledge-{fingerprint[:16]}.local.',
                        properties={'id': fingerprint, 'v': '1'},
                    )
                    publisher = Zeroconf(interfaces=ips)
                    publisher.register_service(record, allow_name_change=True)
                    print(f'Advertising {record.name} on {ips} port {port}')
                current = desired
            if stop.wait(5):
                break
    finally:
        if publisher:
            publisher.close()


if __name__ == '__main__':
    stop = Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    signal.signal(signal.SIGINT, lambda *_: stop.set())
    monitor(os.environ['BIND_ADDRESS'], int(os.environ['PORT']), os.environ['DISPLAY_NAME'], stop)
