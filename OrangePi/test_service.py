import os
import socket
import tempfile
import unittest
from unittest import mock

import service


class ServiceTest(unittest.TestCase):
    def test_poweroff_job(self):
        self.assertTrue(service.is_poweroff("12 poweroff.target start waiting\n"))
        self.assertTrue(service.is_poweroff(" 7 halt.target start running\n"))
        self.assertFalse(service.is_poweroff("12 reboot.target start waiting\n"))
        self.assertFalse(service.is_poweroff("3 purrbot.service restart running\n"))
        self.assertFalse(service.is_poweroff(""))

    @unittest.skipUnless(hasattr(socket, "AF_UNIX"), "нет unix-сокетов")
    def test_notify(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "n")
            with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
                s.bind(path)
                s.settimeout(1)
                with mock.patch.dict(os.environ, {"NOTIFY_SOCKET": path}):
                    service.notify("READY=1")
                self.assertEqual(s.recv(64), b"READY=1")


if __name__ == "__main__":
    unittest.main()
