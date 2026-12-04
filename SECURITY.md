# Sicherheitslücken melden

Bitte melde Sicherheitslücken vertraulich über [GitHub Security Advisories](https://github.com/ObdachloserAffe/NotchDock/security/advisories/new). Beschreibe die betroffene Version, die Auswirkungen und die Schritte zur Reproduktion. Veröffentliche sensible Details erst nach Abstimmung.

Der lokale Handy-Transfer nutzt Schannel (TLS 1.2/1.3) und ein selbstsigniertes Zertifikat pro Sitzung. Das schützt vor passivem Mitlesen. Ohne Prüfung der Identität kann ein aktiver Angreifer im selben Netz einen falschen Server vortäuschen. Die Notch zeigt einen abgekürzten SHA-256-Fingerabdruck zur Gegenprüfung. Nutze vorzugsweise deinen eigenen Hotspot. Kompromittierte Geräte und schädliche Inhalte in empfangenen Dateien liegen außerhalb dieses Schutzes.

Gemerkte Geräte speichern ein rotierendes Token im lokalen Speicher der HTTPS-Origin. NotchDock speichert dessen SHA-256-Hash. Der nicht exportierbare CNG-Schlüssel der Sitzung liegt im Benutzerspeicher des Windows-Schlüsselanbieters. Er wird beim Ende der Freigabe gelöscht. Nach einem Absturz räumt NotchDock beim nächsten Start auf.
