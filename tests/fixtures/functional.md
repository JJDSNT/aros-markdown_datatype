# Functional check

Everything a reader may meet, in the order of the list in `docs/native-next.md`.
**Bold**, *italic*, ***both***, ~~struck~~, `inline code`, H&amp;M &copy;, a hard  
break, and a footnote[^1].

[Go to the code](#code-blocks), [external](https://aros.org/), [another document](other.md),
[part of it](other.md#second), [missing](#nowhere), [blocked](javascript:alert), <mail@example.org>.

## Lists and quotes

- one
  - nested
    1. deep
- [x] done
- [ ] open

> A quote with **bold**.
>
> > Inside another.

---

## Tables

| Left | Centre | Right |
|:-----|:------:|------:|
| a | `b` | 1 |
| a longer cell, which wraps when the window is narrow enough | **c** | 22 |

## Pictures

Local: ![a red square](square.png) Missing: ![not there](none.png) Remote: ![remote](https://aros.org/x.png)

## Code blocks

```c
/* backticks */
int main(void) { return 42; }
```

~~~python
# tildes
print("text", 3.14)
~~~

```sh
echo "no colours for this language"; ls -l | grep x
```

    indented code

## HTML

<b>inline</b> and a block:

<div align="center">kept as text</div>

## Scripts

Ação é útil. Ελληνικά, Русский.

שלום עולם, this is **עברית** 123.

مرحبا بالعالم

漢字かな, 한국어, हिन्दी, 👩‍💻.

[Back to the top](#)

[^1]: A note.
