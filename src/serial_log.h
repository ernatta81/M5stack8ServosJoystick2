// Stampa sulla seriale USB senza MAI bloccare il programma.
//
// La CoreS3 usa la USB nativa dell'ESP32-S3. Quando e' collegata a un PC ma
// nessun programma sta leggendo la porta (monitor seriale chiuso), il buffer di
// trasmissione si riempie e Serial.print() resta in attesa: il controllo dei
// servo si fermerebbe. logPrintf() scrive solo se il messaggio sta per intero
// nel buffer, altrimenti lo scarta.
#pragma once

void logPrintf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
