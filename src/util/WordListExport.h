#pragma once

namespace WordListExport {

// Writes every word looked up in every book to /lookups.csv (word, meaning, book), ready for a spreadsheet or Anki.
// Returns the number of words, or -1 when the file could not be written.
int writeCsv();

}  // namespace WordListExport
