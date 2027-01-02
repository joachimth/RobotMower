#ifndef ACCESS_CODE_H
#define ACCESS_CODE_H

#include <Arduino.h>

/**
 * AccessCode klasse - Koden der skal til for at starte og ændre robotten
 *
 * En telefon der har skrevet koden, får en nøgle i en cookie og husker den.
 * Koden og nøglen ligger i flash. Uden en kode virker alt som før.
 * At stoppe robotten kræver aldrig koden.
 */
class AccessCode {
public:
    static const int MIN_LENGTH = 6;
    static const int MAX_LENGTH = 32;
    static const int MAX_ATTEMPTS = 5;
    static const unsigned long LOCK_TIME = 60000;  // Pause efter for mange forkerte forsøg (ms)

    void begin();

    bool isSet() const { return code.length() > 0; }

    /** Må kaldet udføres? cookie er hele Cookie headeren. */
    bool isAllowed(bool isPost, const String& url, const String& cookie) const;
    bool isKnown(const String& cookie) const;

    /** Skriv koden. nullptr når den er rigtig, ellers en fejltekst. */
    const char* login(const String& attempt);

    /** Vælg eller skift kode. Alle andre telefoner skal skrive den nye. */
    const char* change(const String& newCode);

    /** Fjern koden. Kun over USB, så man skal have fat i robotten. */
    void clear();

    /** Cookie headeren til en telefon der er godkendt */
    String getCookie() const;

private:
    String code;
    String key;
    int failures = 0;
    unsigned long lockedSince = 0;
};

extern AccessCode accessCode;

#endif // ACCESS_CODE_H
