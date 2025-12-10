![Credit: 朧月](mascot.jpg)

# Milestone 2 IF2130 Sistem Operasi - 2025/2026

**Kelompok:** factOS

## Anggota Kelompok

| No | Nama Lengkap | NIM |
|:--:|---------------|:----|
| 1 | Natanael I Manurung | 13524021 | 
| 2 | Niko Samuel Simanjuntak | 13524029 | 
| 3 | Irvin Tandiarrang Sumual | 13524030 | 
| 4 | Arina Azka | 13524049 | 

---

## Deskripsi Singkat
Repository ini berisi hasil implementasi Milestone 3 (Chapter 3). Milestone ini melanjutkan sistem dari Milestone 2, menambahkan dukungan virtual memory dan eksekusi program user.

---

## Cara Menjalankan

### 1. Build Sistem
```bash
make clean
make
```
### 2. Membuat Disk Image
```bash
make disk
```
### 3. Build ISO
```bash
make iso
```
### 4. Jalankan di QEMU
```bash
qemu-system-i386 -cdrom bin/OS2025.iso
```
---

## Fitur yang Diimplementasikan
### 3.1 Paging
### 3.2 User Mode
### 3.3 System Call
### 3.4 Shell (User Mode)

---
          
