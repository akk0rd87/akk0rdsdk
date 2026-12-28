// swift-tools-version:5.9
// Медиация Yandex Mobile Ads на iOS: Mintegral и Vungle (на Android - bundle yandexads-bidding).
// Адаптеры Yandex выпускает только как pod'ы MintegralYandexMobileAdsAdapters и VungleYandexMobileAdsAdapters, в его
// Swift-пакете их нет. Здесь те же готовые библиотеки: url - source.http из podspec этой версии, checksum - оттуда же
// (sha256). Подключает tools/ios/akkord_packages.yml.
//
// Обновлять вместе с YandexMobileAds: адаптер требует свою версию Yandex (dependencies в podspec) и свою версию сети -
// первые три числа версии адаптера.
// Podspec: https://github.com/CocoaPods/Specs, поиск по имени pod'а. Yandex 8.7 и новее собраны Xcode 26.5 и новее:
// 8.8.1 с Xcode 26.3 не линкуется.
import PackageDescription

let package = Package(
    name: "YandexMediation",
    platforms: [.iOS(.v15)],
    products: [
        .library(name: "YandexMediation", targets: ["YandexMediation"]),
    ],
    dependencies: [
        .package(url: "https://github.com/yandexmobile/yandex-ads-sdk-ios", "8.6.0"..<"8.7.0"),
        .package(url: "https://github.com/Mintegral-official/MintegralAdSDK-Swift-Package", exact: "8.0.7"),
        .package(url: "https://github.com/Vungle/VungleAdsSDK-SwiftPackageManager", exact: "7.7.5"),
    ],
    targets: [
        .target(
            name: "YandexMediation",
            dependencies: [
                "MintegralYandexMobileAdsAdapters",
                "VungleYandexMobileAdsAdapters",
                .product(name: "YandexMobileAds", package: "yandex-ads-sdk-ios"),
                .product(name: "MintegralAdSDK", package: "MintegralAdSDK-Swift-Package"),
                .product(name: "VungleAdsSDK", package: "VungleAdsSDK-SwiftPackageManager"),
            ]
        ),
        .binaryTarget( // 8.0.7.6
            name: "MintegralYandexMobileAdsAdapters",
            url: "https://ads-mobile-sdk.s3.yandex.net/Yandex/MintegralYandexMobileAdsAdapters/8.0.7.6/cocoapods/d801cd3b-50f2-4027-9ce0-1b0811f18748.zip",
            checksum: "a005f9804b8c41b6cf92f811e4fa3e16a504937673c0060bbbc031a3297ca548"
        ),
        .binaryTarget( // 7.7.5.2
            name: "VungleYandexMobileAdsAdapters",
            url: "https://ads-mobile-sdk.s3.yandex.net/Yandex/VungleYandexMobileAdsAdapters/7.7.5.2/cocoapods/dc58d8b1-a32d-450f-b605-0d4a554cf2ea.zip",
            checksum: "de5be51d2780d00040296be120320b460cadf51752ae2a2cf267c150fb0169dc"
        ),
    ]
)
