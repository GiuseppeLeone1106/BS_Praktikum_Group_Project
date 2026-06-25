#include "keyValStore.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/sem.h>

typedef struct {
    char key[MAX_KEY_LEN];
    char value[MAX_VAL_LEN];
    int used;
} Entry;

// Zeiger auf den Store im Shared Memory
static Entry* store = NULL;

// ID der Semaphore (unser "Schlüssel" für Transaktionen)
static int semid = -1;

// Initialisiert Shared Memory UND Semaphore.
// Wird EINMAL im Hauptprozess vor fork() aufgerufen.
void store_init(void) {
    // --- Shared Memory für den Store ---
    int shmid = shmget(IPC_PRIVATE, sizeof(Entry) * MAX_ENTRIES, IPC_CREAT | 0666);
    if (shmid < 0) {
        perror("shmget failed");
        exit(1);
    }
    store = (Entry*) shmat(shmid, NULL, 0);
    if (store == (void*) -1) {
        perror("shmat failed");
        exit(1);
    }
    memset(store, 0, sizeof(Entry) * MAX_ENTRIES);

    // --- Semaphore für Transaktionen ---
    // Eine Semaphore mit Startwert 1 = "Schlüssel ist frei"
    semid = semget(IPC_PRIVATE, 1, IPC_CREAT | 0666);
    if (semid < 0) {
        perror("semget failed");
        exit(1);
    }
    // Startwert auf 1 setzen (Schlüssel verfügbar)
    if (semctl(semid, 0, SETVAL, 1) < 0) {
        perror("semctl failed");
        exit(1);
    }
}

// Sperrt den Zugriff (BEG): nimmt den Schlüssel.
// Ist er weg, wartet der Prozess automatisch bis er frei wird.
void store_lock(void) {
    struct sembuf op;
    op.sem_num = 0;
    op.sem_op = -1;   // -1 = Schlüssel nehmen (runterzählen)
    op.sem_flg = 0;
    semop(semid, &op, 1);
}

// Gibt den Zugriff frei (END): legt den Schlüssel zurück.
void store_unlock(void) {
    struct sembuf op;
    op.sem_num = 0;
    op.sem_op = 1;    // +1 = Schlüssel zurücklegen (hochzählen)
    op.sem_flg = 0;
    semop(semid, &op, 1);
}

static int find_index(char* key) {
    for (int i = 0; i < MAX_ENTRIES; i++) {
        if (store[i].used && strcmp(store[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

// PUT: Wert speichern oder überschreiben
int put(char* key, char* value) {
    int idx = find_index(key);

    if (idx >= 0) {
        strncpy(store[idx].value, value, MAX_VAL_LEN - 1);
        store[idx].value[MAX_VAL_LEN - 1] = '\0';
        return 1;
    }

    for (int i = 0; i < MAX_ENTRIES; i++) {
        if (!store[i].used) {
            strncpy(store[i].key, key, MAX_KEY_LEN - 1);
            store[i].key[MAX_KEY_LEN - 1] = '\0';
            strncpy(store[i].value, value, MAX_VAL_LEN - 1);
            store[i].value[MAX_VAL_LEN - 1] = '\0';
            store[i].used = 1;
            return 0;
        }
    }

    return -1;
}

// GET: Wert abrufen
int get(char* key, char* res) {
    int idx = find_index(key);
    if (idx < 0) return -1;

    strncpy(res, store[idx].value, MAX_VAL_LEN - 1);
    res[MAX_VAL_LEN - 1] = '\0';
    return 0;
}

// DEL: Eintrag löschen
int del(char* key) {
    int idx = find_index(key);
    if (idx < 0) return -1;

    store[idx].used = 0;
    memset(store[idx].key, 0, MAX_KEY_LEN);
    memset(store[idx].value, 0, MAX_VAL_LEN);
    return 0;
}