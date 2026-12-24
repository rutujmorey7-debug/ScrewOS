#pragma once
static const char* const kRss = R"(<?xml version="1.0"?>
<rss version="2.0" xmlns:media="http://search.yahoo.com/mrss/" xmlns:content="http://purl.org/rss/1.0/modules/content/">
<channel><title>T</title>
<item><title>First &amp; best</title><link>https://example.org/1</link>
 <description>&lt;p&gt;Hello &lt;b&gt;world&lt;/b&gt; &amp;amp; more&lt;/p&gt;</description>
 <pubDate>Tue, 01 Dec 2026 10:00:00 GMT</pubDate><media:thumbnail url="https://img.example.org/a.jpg"/></item>
<item><title>No image, picture in body</title><link>https://example.org/2</link>
 <description>short</description><content:encoded><![CDATA[<p><img src="https://img.example.org/body.png"> text</p>]]></content:encoded>
 <pubDate>Wed, 02 Dec 2026 10:00:00 GMT</pubDate></item>
<item><title>Bad link</title><link>javascript:alert(1)</link><description>x</description></item>
<item><title>Insecure image</title><link>https://example.org/3</link><media:content url="http://img.example.org/a.jpg" medium="image"/></item>
<item><title></title><link>https://example.org/4</link></item>
</channel></rss>)";

static const char* const kAtom = R"(<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom"><title>A</title>
<entry><title>Atom entry</title><link rel="self" href="https://example.org/self"/><link rel="alternate" href="https://example.org/atom1"/>
<updated>2026-12-03T08:30:00Z</updated><summary type="html">&lt;i&gt;Summary&lt;/i&gt; text</summary></entry>
</feed>)";

