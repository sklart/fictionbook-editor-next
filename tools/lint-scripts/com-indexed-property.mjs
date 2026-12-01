// ESLint parses standard ES3, while Microsoft JScript accepts this COM propput.
// Normalize only confirmed statements in the lint input.
const noteCreationPath = /^runtime\/Scripts\/(?:02_Примечания|03_Комментарии)\/0[1-6]_[^/]+\.js$/;
const noteRenumberingPath = "runtime/Scripts/02_Примечания/44_Исправить нумерацию сносок (примечаний).js";
const inflateBlockAssignment = /^([ \t]*if \(addSnoska && strConst3==""\) window\.external\.inflateBlock\(newSection\.lastChild\))=true;(?=\r?$)/gm;
const inflateEmptyParagraphAssignment = /^([ \t]*window\.external\.inflateBlock\(emptyP\)) = true;(?=\r?$)/gm;

export function isNoteCreationPath(filePath) {
  return noteCreationPath.test(filePath.replace(/\\/g, "/"));
}

export function needsComIndexedPropertyNormalization(filePath) {
  return isNoteCreationPath(filePath) || filePath.replace(/\\/g, "/") === noteRenumberingPath;
}

export function normalizeComIndexedProperty(filePath, source) {
  if (filePath.replace(/\\/g, "/") === noteRenumberingPath)
    return source.replace(inflateEmptyParagraphAssignment, "$1;");
  if (!isNoteCreationPath(filePath)) return source;
  return source.replace(inflateBlockAssignment, "$1;");
}
