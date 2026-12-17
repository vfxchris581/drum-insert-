#include "Library.h"
#include "../host/PluginScanManager.h"

namespace di
{

namespace
{
    const juce::Identifier idRoot ("DRUMINSERT_LIBRARY");

    juce::String kindId (LibraryKind k)
    {
        switch (k)
        {
            case LibraryKind::groove:  return "groove";
            case LibraryKind::preset:  return "preset";
            case LibraryKind::drumMap: return "drummap";
        }
        return {};
    }
}

Library::Library (juce::File r)
    : root (r != juce::File() ? r : PluginScanManager::getSettingsDirectory().getChildFile ("Library"))
{
}

juce::String Library::extensionFor (LibraryKind k)
{
    switch (k)
    {
        case LibraryKind::groove:  return ".digroove";
        case LibraryKind::preset:  return ".dipreset";
        case LibraryKind::drumMap: return ".drummap";
    }
    return {};
}

juce::File Library::getFolder (LibraryKind k) const
{
    switch (k)
    {
        case LibraryKind::groove:  return root.getChildFile ("Grooves");
        case LibraryKind::preset:  return root.getChildFile ("Presets");
        case LibraryKind::drumMap: return root.getChildFile ("DrumMaps");
    }
    return root;
}

juce::File Library::fileFor (LibraryKind k, const juce::String& name) const
{
    auto legal = juce::File::createLegalFileName (name.trim());
    if (legal.isEmpty()) legal = "Untitled";
    return getFolder (k).getChildFile (legal + extensionFor (k));
}

bool Library::exists (LibraryKind k, const juce::String& name) const
{
    return fileFor (k, name).existsAsFile();
}

juce::Array<LibraryItem> Library::list (LibraryKind k) const
{
    juce::Array<LibraryItem> items;

    for (const auto& f : getFolder (k).findChildFiles (juce::File::findFiles, false, "*" + extensionFor (k)))
    {
        // Only read the header attributes; content stays on disk until loaded.
        if (auto xml = juce::parseXML (f); xml != nullptr && xml->hasTagName (idRoot.toString())
                                           && xml->getStringAttribute ("kind") == kindId (k))
            items.add ({ f, xml->getStringAttribute ("name", f.getFileNameWithoutExtension()),
                         xml->getStringAttribute ("detail"), f.getLastModificationTime() });
    }

    std::sort (items.begin(), items.end(), [] (const LibraryItem& a, const LibraryItem& b)
               { return a.name.compareNatural (b.name) < 0; });
    return items;
}

juce::Result Library::save (LibraryKind k, const juce::String& name, const juce::String& detail, const juce::ValueTree& content)
{
    if (name.trim().isEmpty())
        return juce::Result::fail ("Please give it a name.");

    const auto folder = getFolder (k);
    if (! folder.createDirectory())
        return juce::Result::fail ("Cannot create " + folder.getFullPathName());

    juce::XmlElement xml (idRoot);
    xml.setAttribute ("kind", kindId (k));
    xml.setAttribute ("version", 1);
    xml.setAttribute ("name", name.trim());
    xml.setAttribute ("detail", detail);
    if (auto c = content.createXml())
        xml.addChildElement (c.release());

    const auto target = fileFor (k, name);
    juce::TemporaryFile temp (target);
    if (! xml.writeTo (temp.getFile()) || ! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not write " + target.getFullPathName());

    return juce::Result::ok();
}

std::optional<juce::ValueTree> Library::load (const juce::File& f) const
{
    auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName (idRoot.toString()) || xml->getFirstChildElement() == nullptr)
        return std::nullopt;
    return juce::ValueTree::fromXml (*xml->getFirstChildElement());
}

std::optional<LibraryKind> Library::kindOf (const juce::File& f) const
{
    auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName (idRoot.toString()))
        return std::nullopt;
    const auto k = xml->getStringAttribute ("kind");
    for (auto kind : { LibraryKind::groove, LibraryKind::preset, LibraryKind::drumMap })
        if (k == kindId (kind))
            return kind;
    return std::nullopt;
}

juce::Result Library::rename (const juce::File& f, const juce::String& newName)
{
    const auto kind = kindOf (f);
    auto xml = juce::parseXML (f);
    if (! kind.has_value() || xml == nullptr)
        return juce::Result::fail ("Not a library file.");
    if (newName.trim().isEmpty())
        return juce::Result::fail ("Please give it a name.");

    const auto target = fileFor (*kind, newName);
    if (target != f && target.existsAsFile())
        return juce::Result::fail ("\"" + newName.trim() + "\" already exists.");

    xml->setAttribute ("name", newName.trim());
    if (! xml->writeTo (target))
        return juce::Result::fail ("Could not write " + target.getFullPathName());
    if (target != f)
        f.deleteFile();
    return juce::Result::ok();
}

bool Library::remove (const juce::File& f)
{
    // Deleted items go to the trash/recycle bin where the OS has one, so mistakes can be undone.
    return f.moveToTrash() || f.deleteFile();
}

} // namespace di
