#ifndef KEYVALSTORE_H
#define KEYVALSTORE_H

#define MAX_ENTRIES 100
#define MAX_KEY_LEN 64
#define MAX_VAL_LEN 256

// Initialisiert Shared Memory und Semaphore.
// Muss EINMAL vor fork() aufgerufen werden.
void store_init(void);

// Für Transaktionen: exklusiven Zugriff sperren / freigeben
void store_lock(void);
void store_unlock(void);

int put(char* key, char* value);
int get(char* key, char* res);
int del(char* key);

#endif