// Hvad hver fejl betyder, og hvad man skal gøre. Den første der passer, bruges.
// Teksterne til venstre kommer fra handleError() og mowingNote i firmwaren.

const LIFT = 'Vent, til kniven står helt stille, før du rører ved robotten.';

const ERROR_HELP = [
    [/tilted/i, 'Robotten er vippet eller løftet', [
        LIFT,
        'Stil robotten på et plant sted. Den stopper ved mere end 30 graders hældning.',
        'Er plænen stejl der, så lad den klippe uden om stedet.'
    ]],
    [/sidder fast|turn timeout|stuck in/i, 'Robotten sidder fast', [
        LIFT,
        'Fjern det, den hænger i, og se efter græs omkring hjulene.',
        'Kør den fri med Kør selv. Så kan den fortsætte derfra.'
    ]],
    [/critical battery/i, 'Batteriet til elektronikken er fladt', [
        'Sluk robotten, og oplad batteriet med det samme. Et LiPo batteri tager skade af at stå fladt.',
        'Klipningen er gemt og kan fortsættes bagefter.'
    ]],
    [/intet signal fra kablet/i, 'Robotten kan ikke høre kablet', [
        'Se, om senderen er tændt og sender.',
        'Er den det, så led efter et brud på kablet.',
        'Robotten fortsætter ikke uden signal, medmindre du slår kablet fra i Opsætning.'
    ]],
    [/uden for kablet/i, 'Robotten er uden for kablet', [
        LIFT,
        'Flyt den ind i haven, eller kør den ind med Kør selv.',
        'Er den allerede inde, så kalibrér kablet igen i Opsætning.'
    ]],
    [/ind over kablet/i, 'Robotten kunne ikke komme ind over kablet igen', [
        LIFT,
        'Se, om noget spærrer, eller om hjulene spinder.',
        'Kør den ind i haven med Kør selv.'
    ]],
    [/kan ikke finde kablet|hjemkørslen|blive stoppet/i, 'Hjemkørslen blev afbrudt', [
        'Kør robotten hjem med Kør selv.',
        'Kunne den ikke finde kablet, så se, om senderen er tændt.'
    ]],
    [/spærrer vejen/i, 'Noget spærrer vejen hjem', ['Fjern det, der står ved kablet, og prøv igen.']],
    [/calibration timeout/i, 'Kalibreringen tog for lang tid', ['Prøv igen. Robotten skal stå stille på jorden.']],
    [/stopknappen/i, 'Stopknappen er trykket ind', [
        'Træk stopknappen ud, når det er sikkert.',
        'Er den ikke trykket ind, så se ledningen til den efter.'
    ]],
    [/robotten er løftet/i, 'Robotten er løftet', [
        LIFT,
        'Stil den ned på plænen igen.',
        'Står den allerede ned, så se ledningen til løftekontakten efter.'
    ]],
    [/kofangeren/i, 'Kofangeren er trykket ind', [
        LIFT,
        'Fjern det, den er kørt ind i, og se, om kofangeren kan bevæge sig frit.',
        'Er den fri, så se ledningen til den efter.'
    ]],
    [/sikkerhedssensorerne/i, 'Ingen kontakt til sikkerhedssensorerne', [
        'Sluk robotten, og se ledningerne til sensorerne efter.',
        'Robotten kører ikke, før der er kontakt igen.'
    ]],
    [/hjul(ene)? drejer ikke/i, 'Et hjul drejer ikke', [
        LIFT,
        'Fjern græs og andet omkring hjulene.',
        'Drejer hjulene frit, så se ledningerne til hjulsensorerne efter.'
    ]],
    [/initialization failed/i, 'En del af elektronikken svarer ikke', [
        'Sluk robotten, og se ledningerne efter.',
        'Tænd den igen. Kommer fejlen tilbage, så se loggen under Opsætning.'
    ]],
    [/retningssensoren/i, 'Retningssensoren svarer ikke', [
        'Sluk robotten, og se efter, om ledningerne til sensoren sidder fast.',
        'Tænd den igen, mens den står stille.'
    ]]
];

// Klipningen stoppede, uden at det er en fejl
const STOP_HELP = [
    [/maks klippetid/i, 'Klippetiden er brugt. Skift eller oplad motorbatteriet, og fortsæt.'],
    [/være fladt/i, 'Batteriet til elektronikken er ved at være fladt. Oplad det, før du fortsætter.'],
    [/slukket eller genstartet/i, 'Robotten blev slukket eller genstartet undervejs.']
];

function errorHelp(error) {
    const match = ERROR_HELP.find(entry => entry[0].test(error));
    return match ? { title: match[1], steps: match[2] }
                 : { title: error, steps: ['Gå hen til robotten, og ret det, der er galt.', 'Nulstil derefter fejlen.'] };
}

// Kort forklaring på hvorfor en klipning stoppede, til kortet og historikken
function stopReason(reason) {
    if (!reason) {
        return 'Du stoppede den.';
    }
    const stop = STOP_HELP.find(entry => entry[0].test(reason));
    return stop ? stop[1] : errorHelp(reason).title + '.';
}
