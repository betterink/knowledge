import hashlib
import unittest
from unittest.mock import Mock, patch

from discovery import addresses, identity, monitor


class DiscoveryTest(unittest.TestCase):
    @patch('discovery.ifaddr.get_adapters')
    def test_private_lan_only(self, adapters):
        def adapter(name, ip):
            item = Mock(ips=[Mock(is_IPv4=True, ip=ip)])
            item.name = name
            return item

        adapters.return_value = [
            adapter('lo', '127.0.0.1'), adapter('docker0', '172.17.0.1'),
            adapter('eth0', '192.168.1.5'), adapter('wlan0', '10.0.0.2'),
            adapter('eth1', '203.0.113.1'),
        ]
        self.assertEqual(addresses('0.0.0.0'), ['10.0.0.2', '192.168.1.5'])
        self.assertEqual(addresses('192.168.1.5'), ['192.168.1.5'])
        self.assertEqual(addresses('127.0.0.1'), [])

    def test_health_requires_matching_certificate(self):
        fingerprint = hashlib.sha256(b'certificate').hexdigest()
        health = dict(status='ok', instance_id=fingerprint)
        self.assertEqual(identity(health, b'certificate'), fingerprint)
        with self.assertRaises(ValueError):
            identity(health, b'other')
        with self.assertRaises(ValueError):
            identity(dict(health, status='starting'), b'certificate')

    @patch('discovery.Zeroconf')
    @patch('discovery.probe')
    @patch('discovery.addresses', return_value=['192.168.1.5'])
    def test_publish_recover_rotate_and_stop(self, interfaces, probe, publisher):
        probe.side_effect = [OSError(), 'a', 'a', OSError(), 'a', 'b']
        stop = Mock()
        stop.wait.side_effect = [False] * 5 + [True]
        monitor('0.0.0.0', 9443, 'Home Vault', stop)
        self.assertEqual(publisher.call_count, 3)
        self.assertEqual(publisher.return_value.close.call_count, 3)
        calls = publisher.return_value.register_service.call_args_list
        records = [call.args[0] for call in calls]
        self.assertEqual([record.properties[b'id'] for record in records], [b'a', b'a', b'b'])
        self.assertEqual(records[0].properties[b'v'], b'1')
        self.assertEqual(records[0].port, 9443)
        self.assertEqual(records[0].name, 'Home Vault._knowledge._tcp.local.')
