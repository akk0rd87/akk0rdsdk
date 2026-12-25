import base64
import plistlib


# Профиль, созданный самим Xcode (Xcode managed): ручная подпись (signingStyle manual) его не принимает —
# exportArchive падает «is Xcode managed, but signing settings require a manually managed profile»
def isXcodeManaged(profileContent):
    raw = base64.b64decode(profileContent)
    start = raw.find(b'<?xml')
    end = raw.find(b'</plist>')
    if start < 0 or end < 0:
        return False
    return bool(plistlib.loads(raw[start:end + len(b'</plist>')]).get('IsXcodeManaged', False))


# Сначала ручные профили, среди них — с самым поздним сроком. Профили с одним сертификатом истекают
# одновременно; при равном сроке берём самый новый — перевыпущенный, например, после добавления возможности
# App ID (createdDate App Store Connect отдаёт не всегда)
def sortProfiles(profiles):
    return sorted(profiles, key=lambda p: (not isXcodeManaged(p.profileContent), p.expirationDate, p.createdDate), reverse=True)
