# python3 -m unittest discover -s tools/ios
import base64
import plistlib
import unittest
from types import SimpleNamespace

from profileChoice import isXcodeManaged, sortProfiles


def profile(name, managed, expires='2027-10-15', created=''):
    plist = {'Name': name}
    if managed is not None:
        plist['IsXcodeManaged'] = managed
    signed = b'\x30\x82cms' + plistlib.dumps(plist) + b'\x00signature'
    return SimpleNamespace(name=name, expirationDate=expires, createdDate=created, profileContent=base64.b64encode(signed).decode())


class ProfileChoice(unittest.TestCase):
    def first(self, *profiles):
        return sortProfiles(profiles)[0].name

    def test_the_mark_of_xcode_is_read(self):
        self.assertTrue(isXcodeManaged(profile('x', True).profileContent))
        self.assertFalse(isXcodeManaged(profile('x', False).profileContent))
        self.assertFalse(isXcodeManaged(profile('x', None).profileContent))

    # Pixel Tanks, 2026-12-26: оба с одним сроком, профиль Xcode в ответе первый
    def test_a_manual_profile_goes_before_xcodes(self):
        self.assertEqual(self.first(profile('xcode', True), profile('manual', False)), 'manual')
        self.assertEqual(self.first(profile('manual', False), profile('xcode', True)), 'manual')
        self.assertEqual(self.first(profile('xcode', True, '2028-01-01'), profile('manual', False)), 'manual')

    def test_among_manual_the_latest_as_before(self):
        self.assertEqual(self.first(profile('old', False, '2027-01-01'), profile('new', False, '2027-10-15')), 'new')
        self.assertEqual(self.first(profile('old', False, created='2026-01-01'), profile('new', False, created='2026-11-19')), 'new')

    def test_only_xcodes_is_still_chosen(self):
        self.assertEqual(self.first(profile('xcode', True)), 'xcode')


if __name__ == '__main__':
    unittest.main()
