// Copyright (c) 2026 Arushi Agarwal
// SPDX-License-Identifier: MIT

#include "index/inverted_index.h"

#include <algorithm>
#include <mutex>

#include "index/tokenizer.h"

namespace dse {
namespace index {

DocId InvertedIndex::AddDocument(const IndexedDocument& doc) {
  std::vector<std::string> body_tokens = Tokenizer::Tokenize(doc.body_text);
  std::vector<std::string> title_tokens = Tokenizer::Tokenize(doc.title);

  std::unique_lock<std::shared_mutex> lock(mutex_);
  DocId id = static_cast<DocId>(documents_.size());

  DocumentMeta meta;
  meta.url = doc.url;
  meta.title = doc.title;
  // Cut at 280 bytes, backing off so a multi-byte UTF-8 character is never
  // split (a split character makes the JSON response invalid).
  size_t cut = std::min<size_t>(280, doc.body_text.size());
  while (cut > 0 && cut < doc.body_text.size() &&
         (static_cast<unsigned char>(doc.body_text[cut]) & 0xC0) == 0x80) {
    --cut;
  }
  meta.snippet = doc.body_text.substr(0, cut);
  meta.body_length = static_cast<uint32_t>(body_tokens.size());
  meta.title_length = static_cast<uint32_t>(title_tokens.size());
  documents_.push_back(std::move(meta));
  total_body_length_ += body_tokens.size();

  std::unordered_map<std::string, Posting> per_term;
  for (uint32_t pos = 0; pos < body_tokens.size(); ++pos) {
    Posting& p = per_term[body_tokens[pos]];
    p.doc_id = id;
    p.body_freq++;
    p.body_positions.push_back(pos);
  }
  for (uint32_t pos = 0; pos < title_tokens.size(); ++pos) {
    Posting& p = per_term[title_tokens[pos]];
    p.doc_id = id;
    p.title_freq++;
    p.title_positions.push_back(pos);
  }

  for (auto& [term, posting] : per_term) {
    postings_[term].push_back(std::move(posting));
  }

  return id;
}

std::shared_lock<std::shared_mutex> InvertedIndex::ReadLock() const {
  return std::shared_lock<std::shared_mutex>(mutex_);
}

const std::vector<Posting>* InvertedIndex::GetPostingsLocked(
    const std::string& term) const {
  auto it = postings_.find(term);
  return it == postings_.end() ? nullptr : &it->second;
}

const DocumentMeta* InvertedIndex::GetDocumentMetaLocked(DocId id) const {
  return id < documents_.size() ? &documents_[id] : nullptr;
}

double InvertedIndex::AverageBodyLengthLocked() const {
  if (documents_.empty()) return 0.0;
  return static_cast<double>(total_body_length_) / documents_.size();
}

const std::vector<Posting>* InvertedIndex::GetPostings(
    const std::string& term) const {
  auto lock = ReadLock();
  return GetPostingsLocked(term);
}

const DocumentMeta* InvertedIndex::GetDocumentMeta(DocId id) const {
  auto lock = ReadLock();
  return GetDocumentMetaLocked(id);
}

size_t InvertedIndex::DocumentCount() const {
  auto lock = ReadLock();
  return DocumentCountLocked();
}

double InvertedIndex::AverageBodyLength() const {
  auto lock = ReadLock();
  return AverageBodyLengthLocked();
}

uint32_t InvertedIndex::DocFrequency(const std::string& term) const {
  auto lock = ReadLock();
  const auto* postings = GetPostingsLocked(term);
  return postings == nullptr ? 0 : static_cast<uint32_t>(postings->size());
}

}  // namespace index
}  // namespace dse
