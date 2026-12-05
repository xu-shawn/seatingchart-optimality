# The seating chart problem

Students sit in a room of `R` rows with `C` seats each (`C` even). Each row is split into tables of
two neighbouring seats (seats 1–2, 3–4, …), so every student has exactly one tablemate.

Every student lists friends and enemies; the lists need not be mutual. A seating's **score** is the
total happiness of all students:

$$\text{score} = \sum_{i} \Big( \sum_{f \in \text{friends}(i)} \frac{4}{d_{if}^2} \;-\; \sum_{e \in \text{enemies}(i)} \frac{3}{d_{ie}^2} \;+\; g_i \Big)$$

* `d` is the Euclidean distance between seats: neighbouring seats in a row or a column are 1 apart.
* `g_i` is +5 if student `i`'s tablemate is on `i`'s friend list, −5 if on `i`'s enemy list,
  and 0 otherwise.

## Input format

Blocks separated by blank lines:

```
2 4                                     rows, seats per row

Jonathan                                one student per line
Melissa
...

Jonathan: Melissa,Kaitlyn,Roughgarden   friend lists (may be empty)
...

Roughgarden: Milwaukee,Jonathan         enemy lists
...
```

A seating file has the same layout, but the students are listed in seat order (row by row, left to
right).

## Task

`6_by_8.txt` has 48 students in 6 rows × 8 seats (24 tables). The seating `6_by_8_312.txt`
scores **312.7800207804074**. Find a better seating, or prove that none exists.
