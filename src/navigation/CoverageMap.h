#ifndef COVERAGE_MAP_H
#define COVERAGE_MAP_H

#include <Arduino.h>

/**
 * CoverageMap klasse - Kort over hvor robotten har kørt, klippet og mødt noget
 *
 * Kortet ligger i feltets retning: "frem" er startretningen, "højre" er til
 * højre for den. Cellerne gøres større, hvis feltet er stort.
 */
class CoverageMap {
public:
    enum Cell { UNSEEN = 0, DRIVEN = 1, CUT = 2, OBSTACLE = 3 };
    static const int SIZE = 128;

    /** Ryd kortet og læg feltet midt på det (mål i cm) */
    void begin(int fieldLength, int fieldWidth, bool fieldLeft);

    /** Markér en cirkel omkring et punkt. Klippet græs bliver ved med at være klippet. */
    void mark(float forward, float right, float radius, Cell value);

    /** Klippet areal i m² */
    float getCutArea() const;

    /** Kortet som JSON. Kun den del der er brugt, én række tal pr. linje. */
    String toJSON(float robotForward, float robotRight) const;

    /** Rå celler, så kortet kan gemmes. Kald begin() før og recount() efter indlæsning. */
    static const int BYTES = SIZE * SIZE / 4;
    uint8_t* data() { return cells; }
    void recount();

private:
    Cell get(int row, int col) const;
    void set(int row, int col, Cell value);

    uint8_t cells[BYTES] = {};
    int cellSize = 20;              // cm
    float originForward = 0;        // Position af celle 0,0 (cm)
    float originRight = 0;
    volatile int cutCells = 0;
};

#endif // COVERAGE_MAP_H
