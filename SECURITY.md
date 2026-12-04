# Sicherheitslücken melden

Bitte melde Sicherheitslücken vertraulich über [GitHub Security Advisories](https://github.com/ObdachloserAffe/NotchDock/security/advisories/new). Beschreibe die betroffene Version, die Auswirkungen und die Schritte zur Reproduktion. Veröffentliche sensible Details erst nach Abstimmung.

Der Handy-Transfer verwendet unverschlüsseltes HTTP. Nutze ihn ausschließlich in einem vertrauenswürdigen lokalen Netz.

Für gemerkte Geräte speichert der Browser ein Geräte-Token im lokalen Speicher der Origin aus PC-IP und Port. NotchDock speichert nur den SHA-256-Hash des Tokens. Ein im WLAN mitgelesenes Token lässt sich bis zu seiner nächsten erfolgreichen Nutzung, zum Vergessen oder zum Ablauf missbrauchen. Die Rotation entwertet das vorige Token, auch wenn jemand anderes es zuerst verwendet. Ein anderer Dienst, der später exakt dieselbe IP und denselben Port verwendet, kann auf den Browser-Speicher dieser Origin zugreifen. In den Einstellungen lässt sich das Merken abschalten oder eine separate Bestätigung am PC erzwingen.
